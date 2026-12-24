# `src/runtime/` — pure-HolyPHP zero-libc runtime

Goal: replace the C `libhphp_rt.a` layer by layer with HolyPHP source that builds
under `hphp build --freestanding` (static ELF, no libc, no dynamic loader, `nm -u` empty).
Everything sits on the compiler builtins `linux_syscall0..6`, `str_data_ptr`,
`u8_at/u8_set/u64_at/u64_set` and `strlen`.

```
linux_x86_64.hphp   syscall numbers, flags, errno, sys_* wrappers        (leaf)
      ^
alloc.hphp          rt_init/alloc/realloc/calloc/free + memcpy/memset/memcmp
      ^
str.hphp            HolyPHP-ABI strings            vec.hphp   growable i64 vector
      ^                                                  ^
io.hphp             console + whole-file I/O       map.hphp   i64 / rt_str hash maps
                                                   sb.hphp    growable StringBuilder
selftest.hphp       end-to-end check (exit code 42 = pass)
mini_kv.hphp        zero-libc key=value file parser & report mini-app (exit 42 = pass)
```

Use it: `import "src/runtime/io.hphp";` (relative path from the importing file), call
`rt_init()` first thing in `kernel_main`.
Verify: `hphp build --freestanding src/runtime/selftest.hphp -o /tmp/st && /tmp/st; echo $?` -> `42`.

## Conventions

* **Pointers and handles are `int`** (raw addresses). `0` = null / failure.
* **Status codes**: `0` success, negative `-errno` failure (`sys_is_err($r)` is
  `$r < 0 && $r > -4096`). Allocators return `0` on failure.
* **Raw memory builtins** need `unsafe { }`. `u8_at($p, $i)` is byte-indexed,
  `u64_at($p, $i)` is **8-byte-indexed** (`[p + 8*i]`), `u32_at` is 4-byte-indexed.
* **Name prefixes**: `sys_` (kernel), `rt_` (runtime), `Linux*` / `Rt*` (const classes).
  Function names are global — the loader flattens all imports.

## Freestanding constraints that shaped the code

| Constraint | Consequence |
|---|---|
| Constant globals in imported files are merged into the root program (`load_program()` preserves `load_is_const_global_stmt()` entries) | `alloc.hphp` stores its ASLR-safe control-page pointer in the imported `.bss` global `$g_rt_heap_state` and initializes lazily via `sys_mmap(0, ...)`. |
| `int / int` lowers to **f64 division** (`hpbi_intdiv` is unsupported too) | No integer `/` anywhere; `rt_str_from_int` uses `%` + multiply-by-inverse-of-5. Use shifts and `%`. |
| Parameters are immutable | Copy to a local before mutating. |
| `u8_at`… are *unsafe functions* | Wrapped in `unsafe { }` blocks. |

## ABI

**String object** (identical to compiler rodata literals, see `isel_emit_rodata_strings`):

```
+0  u64 len   +8 u64 cap (0 = rodata literal)   +16 u32 hash (0 = lazy)
+20 u32 rc (1 owned, 0xFFFFFFFF immortal)       +24 bytes... NUL
```

`str_data_ptr($s) == object + 24`. Note: the original brief said bytes at +16; the
compiler really emits hash/rc in between, so this module follows the compiler.
A handle is the object address (`int`). `rt_str_from_lit(string)` copies a compiler
string into a heap string; `rt_lit_cstr(string)` gives its C-string address.

**Heap block**: 16-byte header (`size|flags`, cookie) then 16-byte-aligned payload.
Small (<= 2048 total): exact 16-byte classes; medium (<= 64 KiB): power-of-two classes;
large: direct `mmap`/`munmap`. Free lists are LIFO, blocks come from 1 MiB chunks, chunk
tails are split into free blocks. No coalescing (documented non-goal for now).

**Vector**: 24-byte header `{len, cap, data}`, elements are i64.

## Exported API

* `linux_x86_64.hphp`: `sys_read sys_write sys_openat sys_close sys_mmap sys_munmap sys_lseek sys_fstat sys_exit_group sys_getpid sys_clock_gettime sys_is_err sys_errno`; classes `LinuxSys LinuxFlags LinuxErr`.
* `alloc.hphp`: `rt_init rt_alloc rt_calloc rt_realloc rt_free rt_usable rt_memcpy rt_memmove rt_memset rt_memcmp rt_heap_mapped rt_heap_live` (+ internals `rt_g_*`, `rt_class_*`, `rt_carve`, ...).
* `str.hphp`: `rt_str_alloc rt_str_from_raw rt_str_from_lit rt_str_from_cstr rt_str_from_int rt_str_len rt_str_cap rt_str_data rt_str_set_len rt_str_concat rt_str_eq rt_str_cmp rt_str_substr rt_str_indexof rt_str_free rt_cstr_len rt_lit_cstr`.
* `vec.hphp`: `rt_vec_new rt_vec_len rt_vec_cap rt_vec_data rt_vec_reserve rt_vec_push rt_vec_pop rt_vec_get rt_vec_set rt_vec_free`.
* `map.hphp`: `rt_imap_{new,len,set,get,has,del,free}` (`i64 -> i64`) and `rt_smap_{new,len,set,get,has,del,free}` (`rt_str handle -> i64`, open-addressing, power-of-2 capacity, 70% load rehash, tombstones).
* `sb.hphp`: `rt_sb_{new,len,cap,reset,reserve,put_byte,put_raw,put_lit,put_str,put_int,finish,free}` (growable byte buffer producing NUL-terminated HolyPHP-ABI `rt_str` handles).
* `io.hphp`: `rt_write_fd rt_print_raw rt_eprint_raw rt_print_lit rt_println_lit rt_eprint_lit rt_eprintln_lit rt_print_str rt_println_str rt_print_int rt_println_int rt_file_write_all rt_file_read_all rt_exit`.

## Roadmap — replacing `libhphp_rt.a`

1. **Done**: syscalls, ASLR-safe allocator (`$g_rt_heap_state` `.bss` global + lazy `rt_init()`), ABI strings, i64 vectors, open-addressing hash maps (`map.hphp`), StringBuilder (`sb.hphp`), console/file I/O, imported const globals in `loader.hphp`, zero-libc mini-app (`mini_kv.hphp`).
2. Compiler-emitted runtime calls (`hp_str_*`, `hp_arr_*`, `hp_alloc`) re-pointed at `rt_*`.
3. Compiler-emitted runtime calls (`hp_str_*`, `hp_arr_*`, `hp_alloc`) re-pointed at
   `rt_*`: string concat/compare/hash (FNV-1a lazy hash at +16), typed arrays, maps.
4. Refcounting + cycle collector in HolyPHP (rc field at +20 is already honoured).
5. Formatting (`printf`/`sprintf` subset, float printing), time, `getenv/argv` from the
   initial stack, then `hphp build` (hosted programs) links `src/runtime` instead of
   `libhphp_rt.a`; the C archive becomes optional.
