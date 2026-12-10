# HolyPHP Native x86-64 Linux ABI & Runtime Contract

This document is the authoritative ABI specification for the self-hosted HolyPHP compiler (`src/hphp/`). All lowering (`middle/lower.hphp`), optimizer (`middle/opt.hphp`), codegen (`backend/x64_emit.hphp`, `backend/regalloc.hphp`), and linker (`backend/elf_link.hphp`) modules MUST obey these exact layouts, register rules, and runtime symbol contracts.

All struct sizes and offsets below were empirically verified on x86-64 Linux (`LP64`, little-endian, GCC 15 / glibc) against `src/hphpc/runtime/hphp_rt.h`.

---

## 1. Calling Convention (System V AMD64 ABI)

- **Integer / pointer arguments (left to right)**: `rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9`. Additional arguments are pushed onto the stack right-to-left (8-byte slots).
- **Floating-point (`double`) arguments**: `xmm0`..`xmm7`. Additional `double` arguments spill to 8-byte stack slots.
- **Return values**:
  - `int64_t`, `bool`, pointers (`hstr*`, `harr*`, `hobj*`, `hclosure*`, `struct C*`): `rax` (`bool` in low byte `al`, zero-extended to `rax` recommended).
  - `double`: `xmm0`.
  - `hval` (16 bytes): **`rax` = `tag` (low 32 bits), `rdx` = `u` (64-bit payload)**.
  - `i128` (16 bytes): **`rax` = low 64 bits, `rdx` = high 64 bits**.
- **Callee-saved (preserved across calls)**: `rbx`, `rbp`, `r12`, `r13`, `r14`, `r15`, `rsp`.
- **Caller-saved (clobbered by calls)**: `rax`, `rcx`, `rdx`, `rsi`, `rdi`, `r8`, `r9`, `r10`, `r11`, `xmm0`..`xmm15`.
- **Stack alignment**: `rsp` MUST be **16-byte aligned immediately before every `call` instruction** (so upon entering a callee, `rsp % 16 == 8`; `push rbp; mov rbp, rsp` restores 16-byte alignment).
- **Variadic C functions** (if ever called): set `al` = number of XMM registers passed (0..8). Note: generated HolyPHP functions and almost all runtime calls are non-variadic; avoid varargs in generated constructors (emit fixed-arity `<Class>_new(args...)` instead of C `va_list`!).

### Passing `hval` (16 bytes) by Value
`struct hval` has an `int` tag at offset 0 and a union containing `int64_t` / `void*` / `double` at offset 8. Under SysV AMD64 classification, BOTH eightbytes are `INTEGER` class (NEVER `SSE`, even when carrying `HV_FLOAT`!).
- Each `hval` parameter consumes **2 consecutive GP argument registers**:
  - 1st `hval` arg: `rdi` (tag), `rsi` (payload)
  - 2nd `hval` arg: `rdx` (tag), `rcx` (payload)
  - 3rd `hval` arg: `r8` (tag), `r9` (payload)
  - 4th+ `hval` arg (or if fewer than 2 GP regs remain — e.g., 1 `int64_t` + 2 `hval`s leaves 1 GP reg `r9`): the entire 16-byte `hval` is passed on the **stack** (`[rsp+off+0] = tag`, `[rsp+off+8] = payload`). **Never split an `hval` half in a register and half on the stack!**
- To box a `double` in `xmm0` into `hval` in `(tag_reg, pay_reg)`:
  ```asm
  movl $2, %tag_reg        # HV_FLOAT = 2
  movq %xmm0, %pay_reg     # bitcast double -> GP reg
  ```
- To unbox an `HV_FLOAT` payload in `pay_reg` into `xmm0`:
  ```asm
  movq %pay_reg, %xmm0
  ```

### Passing `i128` (16 bytes) by Value
- Same two-GP-register rule as `hval`: `(lo_reg, hi_reg)` in consecutive GP regs (`rdi:rsi`, `rdx:rcx`, `r8:r9`), never split across reg/stack; returned in `rax` (lo) : `rdx` (hi).
- Arithmetic:
  - `add`: `add lo2, lo1; adc hi2, hi1`
  - `sub`: `sub lo2, lo1; sbb hi2, hi1`
  - `neg`: `neg lo; adc $0, hi; neg hi`
  - `mul`: `imul lo1, hi2; imul lo2, hi1; add hi2, hi1; mov lo1, rax; mul lo2; add hi1, rdx` -> `(rax, rdx)`
  - `div` / `mod`: call `hp_i128_div_rt(a, b)` / `hp_i128_mod_rt(a, b)` (no `libgcc` needed).
  - `pow` / `to_str` / `from_str` / `var_dump` / `print_r`: call `hp_i128_pow`, `hp_i128_to_str`, `hp_str_to_i128`, `hp_i128_var_dump`, `hp_i128_print_r`.

---

## 2. `HKind` Tag Enum Values

| Constant | Integer Value | Payload Union Field | Native Unboxed Type |
|---|---:|---|---|
| `HV_NULL` | `0` | (unused, `0`) | — |
| `HV_INT` | `1` | `u.i` (`int64_t`) | `I64` |
| `HV_FLOAT` | `2` | `u.f` (`double` bit-pattern) | `F64` |
| `HV_BOOL` | `3` | `u.b` (`0` or `1`) | `BOOL` (1-byte / 64-bit 0 or 1) |
| `HV_STR` | `4` | `u.s` (`hstr*`) | `PTR` (`hstr*`) |
| `HV_ARR` | `5` | `u.a` (`harr*`) | `PTR` (`harr*`) |
| `HV_OBJ` | `6` | `u.p` (`void*` / `hobj*`) | `PTR` (`struct C*`) |
| `HV_CLO` | `7` | `u.c` (`hclosure*`) | `PTR` (`hclosure*`) |

---

## 3. Exact Runtime Struct Layouts & Field Offsets

### `hval` — 16 bytes (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 4 | `tag` | `int32_t` (`HKind`) |
| `4` | 4 | *(padding)* | — |
| `8` | 8 | `u` | `int64_t` / `double` / `bool` / `void*` |

### `hstr` — 24-byte header + flexible `data[]` (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 8 | `len` | `uint64_t` (byte length, binary-safe) |
| `8` | 8 | `cap` | `uint64_t` (`0` for static/literal strings) |
| `16` | 4 | `hash` | `uint32_t` (`0` = uncomputed; non-zero = cached FNV-1a-32) |
| `20` | 4 | `rc` | `uint32_t` (`0xFFFFFFFF` = immortal literal) |
| `24` | `len+1` | `data` | `char[len+1]` (NUL-terminated) |

### Static `.rodata` `hstr` Literals (Zero-Overhead Fast Path)
The runtime (`hp_rc_retain`, `hp_rc_release`, `hp_str_free`, `hp_str_hash`, `hp_str_concat2`, `hp_str_append_v`) NEVER mutates an `hstr` whose `rc == 0xFFFFFFFF`, `cap == 0`, and `hash != 0`.
Therefore, emit every deduplicated string literal directly in `.rodata` (8-byte aligned):
```text
+0:  u64  byte_len
+8:  u64  0              # cap = 0 (immutable literal)
+16: u32  fnv1a_32_nz    # precomputed non-zero FNV-1a-32 hash
+20: u32  0xFFFFFFFF     # UINT32_MAX (immortal refcount)
+24: u8[] bytes + 0x00   # NUL-terminated payload
```
**Exact FNV-1a-32 formula** (must match `hp_str_hash` in `hphp_rt.c`):
```text
h = 2166136261 (0x811c9dc5)
for each byte b in data[0..len-1]:
    h = ((h ^ (b & 0xFF)) * 16777619) & 0xFFFFFFFF
if h == 0: h = 1
```
Loading any string literal in generated code is a single instruction: `lea .Lstr_N(%rip), %reg`.

### `harr` — 72 bytes (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 8 | `len` | `uint64_t` |
| `8` | 8 | `cap` | `uint64_t` |
| `16` | 4 | `rc` | `uint32_t` |
| `20` | 1 | `is_map` | `bool` (+3B pad) |
| `24` | 8 | `next_index` | `int64_t` |
| `32` | 8 | `vals` | `hval*` (16 bytes per element!) |
| `40` | 8 | `keys` | `hval*` (NULL for plain list arrays) |
| `48` | 8 | `index` | `uint32_t*` |
| `56` | 4 | `icap` | `uint32_t` |
| `60` | 4 | `ibudget` | `uint32_t` |
| `64` | 8 | `gc` | `hp_gc_node*` |

- **Inline `count($a)` fast path** (when `$a` is typed `harr*`): `if (!a) return 0; else return *(uint64_t*)(a + 0);`
- **Inline `strlen($s)` fast path** (when `$s` is typed `hstr*`): `if (!s) return 0; else return *(uint64_t*)(s + 0);`
- **Inline unchecked array element load** (when loop bounds check eliminated & `!a->is_map`): `vals = *(hval**)(a + 32); elem = vals[i]` (at byte offset `i * 16`, tag at `+0`, payload at `+8`).

### `hobj` — 40 bytes (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 4 | `rc` | `uint32_t` (+4B pad) |
| `8` | 8 | `drop` | `void (*)(void*)` |
| `16` | 8 | `trace` | `void (*)(void*)` |
| `24` | 8 | `gc` | `hp_gc_node*` |
| `32` | 8 | `weak_refs` | `hp_weak_ref*` |

### User Class / Struct Layout (Single Inheritance)
- Root class (no `extends`):
  - `+0`: `hobj __hp` (40 bytes)
  - `+40`: `int32_t __cls` (4 bytes; runtime class ID for virtual dispatch)
  - `+44` (padded to field alignment): instance fields in declaration order.
- Derived class (`class Sub extends Base`):
  - `+0`: `Base` layout verbatim (padded to 8-byte alignment if needed)
  - `+sizeof(Base)`: `int32_t __cls` (or reuse root's `__cls` at offset `+40` — **simplification for native backend**: every class has ONE `__cls` field at fixed offset **`+40`** right after `hobj`, so any base-or-derived receiver reads its runtime class ID via `movl 40(%rdi), %eax` without walking `__base` chains!).
  - Instance fields follow with natural alignment (`I64`/`F64`/`PTR`: 8B align 8; `HVAL`/`I128`: 16B align 8; `BOOL`: 1B align 1; weak ref `hp_weak_ref*`: 8B align 8). Total struct size padded to a multiple of 8 bytes.
- Object allocation sequence in `<Class>_new`:
  1. `self = hp_alloc(sizeof(Class))` (zero-initialized by `calloc` inside `hp_alloc`)
  2. `hp_object_init_rt(self, <Class>_drop, <Class>_trace, <Class>_clear, hp_free_rt)`
  3. `*(int32_t*)(self + 40) = cls_id`
  4. Initialize non-zero defaults (`string` -> `hp_null_str()`, `array` -> `hp_arr_new()`, declared property defaults in ancestor-to-derived order).
  5. If class (or ancestor) defines `__construct`, call `<DeclClass>___construct(self, args...)`.
  6. Return `self`.

### `hclosure` — 48-byte header + inline env bytes (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 8 | `fn` | `hval (*)(void *args_hval_array)` |
| `8` | 4 | `rc` | `uint32_t` (+4B pad) |
| `16` | 8 | `envsz` | `uint64_t` |
| `24` | 8 | `drop_env` | `void (*)(void *env)` |
| `32` | 8 | `trace_env` | `void (*)(void *env)` |
| `40` | 8 | `gc` | `hp_gc_node*` |
| `48` | `envsz` | `env` | Captured values (`hval` 16B each; by-ref captures `hval*` 8B each; optional `void* hp_this` 8B) |

- Closure invocation:
  - Caller builds an array of `hval` arguments on its stack, calls `hp_closure_call(clo, nargs, args_ptr)` (or `hp_call_value(callee_hval, nargs, args_ptr)` for dynamic callees).
  - Inside `<clo>_impl(void *args_ptr)`: `args_ptr` arrives in `rdi` (`hval[nargs]`); call `hp_closure_env()` -> `rax` points to inline `env` at `+48`. Return `hval` in `rax:rdx`.

### `hp_region` — 32 bytes (align 8)
Opaque 32-byte stack buffer passed by pointer to `hp_region_begin(&r)`, `hp_region_reset(&r)`, `hp_region_end(&r)`, `hp_cleanup_register_region(&r)`, `hp_region_arr_scalars(&r, len, vals)`, `hp_region_str_copy(&r, src)`.

### `hp_foreach_ctx` — 56 bytes (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 8 | `a` | `harr*` |
| `8` | 8 | `s` | `hstr*` |
| `16` | 8 | `pos` | `uint64_t` |
| `24` | 8 | `i` | `int64_t` |
| `32` | 16 | `k` | `hval` (`k.tag` @ `32`, `k.u` @ `40`) |
| `48` | 1 | `is_str` | `bool` (+7B pad) |

- Note on `hp_arr_iter` / `hp_map_iter` / `hp_val_iter` / `hp_str_iter`: because `sizeof(hp_foreach_ctx) == 56 > 16`, SysV AMD64 uses **hidden sret pointer in `rdi`**!
  - Call as: `rdi = &ctx_on_stack`, `rsi = arr_ptr` (or `rsi:rdx` for `hp_val_iter(hval)`), returns `&ctx_on_stack` in `rax`.
- Loop step: `hp_foreach_next(&ctx, &val_hval_slot)` -> returns `bool` (`al`). (Prefer a stack `hval` temp instead of global `hpv_tmp` so nested `foreach` loops and threads never collide!)

### `hp_srcloc` — 16 bytes (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 8 | `file` | `const char*` (NUL-terminated C string in `.rodata`) |
| `8` | 4 | `line` | `uint32_t` |
| `12` | 4 | `col` | `uint32_t` |

### `T_env` (`try`/`catch`/`finally` helper environment) — 544 bytes (align 8)
| Offset | Size | Field | Type |
|---:|---:|---|---|
| `0` | 8 | `self` | `void*` (`$this` if inside method/closure) |
| `8` | 16 | `ret` | `hval` (return value when `act == 1`) |
| `24` | 4 | `act` | `int32_t` (`0`=normal, `1`=return, `2`=break, `3`=continue) (+4B pad) |
| `32` | 512 | `vp[64]` | `void*[64]` (pointers to caller's captured local slots) |

- `hp_try_run(body_fn, catch_fn, &env)` -> returns `hval` (`rax:rdx`):
  - `rdi = body_fn` (`hval (*)(void *env, hval exv)`)
  - `rsi = catch_fn` (`hval (*)(void *env, hval exv)`)
  - `rdx = &env`
  - If returned `tag != HV_NULL` (0), run `finally` block then call `hp_throw(returned_hval)`.

---

## 4. Program Startup, Shutdown & Uncaught Exceptions

Generated `main(int argc, char **argv)` in `.text` (global symbol `main`):
1. Save `rdi` (`argc`) and `rsi` (`argv`).
2. If source-location table emitted: call `hp_set_srcloc_table_rt(&_hp_locs, count)`.
3. Call `hp_native_init_args(argc, argv)` (populates `$argc` and `$argv`).
4. Call `hp_init()`.
5. Initialize program-scope globals (`global $x;`) to their typed zero values (`hp_null`, `hp_null_str()`, `hp_arr_new()`, `0`, `0.0`).
6. Call `hp_main()` (executes top-level statements with a scope cleanup mark).
7. Call `hp_shutdown()`.
8. Return `0` (or `hp_main()` return code) in `eax`.

**Uncaught exceptions**: `hp_throw(hval)` checks `hp_cur_try`; if NULL, it looks up `hp_loc_table[hp_loc]`, prints `<file>:<line>:<col>: error: Uncaught exception: <msg>\n` to stderr, unwinds all cleanups, and calls `exit(255)`.

**Reading `$argc` / `$argv`**: call `hp_native_get_argc()` -> `int64_t` and `hp_native_get_argv()` -> `harr*`.

---

## 5. TLS Cleanup Fast Path

Thread-local `hp_cleanup_len` (`__thread size_t`, 8 bytes) lives in `.tbss` of `libhphp_rt_*.a`.
- **Simple / portable path (Stage 1 bring-up)**:
  - Call `hp_cleanup_mark_rt()` -> `void*` in `rax`.
  - Call `hp_cleanup_pop_to_rt(mark)` (`rdi = mark`).
- **Inline fast path (Optimizer / x86-64 emitter)**:
  - Since generated executables are non-PIE (`-fno-pic`), Local-Exec TLS applies:
    ```asm
    movq %fs:hp_cleanup_len@tpoff, %reg   # R_X86_64_TPOFF32 (reloc type 23)
    ```
  - On scope exit: compare `%reg` against `%fs:hp_cleanup_len@tpoff`; only call `hp_cleanup_pop_to_slow(mark)` if unequal.
- **Dead cleanup-mark elision**: If a function/block has ZERO `hp_cleanup_register_*` calls (e.g., pure scalar / borrow-only functions), emit NO mark and NO pop at all!

---

## 6. Runtime Archives & Zero-GCC Linker Invocation

Built once at compiler-build time by `scripts/build-runtime.sh` into `build/runtime-lib/`:

| Archive | Contents | When Linked |
|---|---|---|
| `libhphp_std.a` | `hphp_std.o`, `hphp_ui.o`, `hphp_wv2.o` | Always |
| `libhphp_rt_st.a` | `hphp_rt_st.o` (`-DHP_RUNTIME_NO_THREADS`), `hphp_abi.o` | Default (no thread builtins referenced) |
| `libhphp_rt_mt.a` | `hphp_rt_mt.o`, `hphp_thr.o`, `hphp_abi.o` | When IR references `hpbi_thr_*`, `hpbi_chan_*`, `hpbi_mutex_*`, `hpbi_barrier_*`, `hpbi_atomic_*`, or `hp_thr_*` |
| `libhphp_uring.a` | `hphp_uring.o` | When IR references `hpbi_stream_*`, `hpbi_epoll_*`, `hpbi_uring_*`, `hpbi_nofile_limit`, `hpbi_accept_emfile`, `hpbi_runtime_stats`, `hpbi_runtime_diag_write`, `hp_stream_*`, or `hp_epoll_*` |
| `libhphp_sqlite.a` | `hphp_sqlite.o`, `sqlite3.o` (with `hp_btree.c`) | When IR references `hpbi_sqlite_*`, `hpbi_bt_*`, `hp_sqlite_*`, or `hp_bt_*` |

### Exact `/usr/bin/ld` Command (ZERO `gcc`, ZERO `libgcc`)
```bash
/usr/bin/ld -m elf_x86_64 --gc-sections \
  -dynamic-linker /lib64/ld-linux-x86-64.so.2 \
  -o <out_exe> \
  /usr/lib/x86_64-linux-gnu/crt1.o \
  /usr/lib/x86_64-linux-gnu/crti.o \
  <prog.o> \
  --start-group \
    <rt_dir>/libhphp_std.a \
    <rt_dir>/libhphp_rt_{st|mt}.a \
    [ <rt_dir>/libhphp_uring.a ] \
    [ <rt_dir>/libhphp_sqlite.a ] \
  --end-group \
  -L/usr/lib/x86_64-linux-gnu -lc -lm \
  /usr/lib/x86_64-linux-gnu/crtn.o
```
- `--start-group ... --end-group` guarantees cyclic symbol references between `libhphp_std.a`, optional modules, and `libhphp_rt_*.a` always resolve cleanly in one pass.
- `--gc-sections` dead-strips every unused runtime function/builtin automatically.

---

## 7. Key Exported Runtime Symbols

- **Lifecycle & ABI shims (`hphp_abi.c` + `hphp_rt.c`)**:
  `hp_init`, `hp_shutdown`, `hp_native_init_args`, `hp_native_get_argc`, `hp_native_get_argv`, `hp_set_srcloc_table_rt`, `hp_set_loc_rt`, `hp_loc`, `hp_loc_table`, `hp_loc_count`, `hp_alloc`, `hp_free_rt`, `hp_object_init_rt`, `hp_echo`, `hp_echo_newline`, `hp_null`, `hp_null_str`, `hp_null_arr`, `hp_i128_div_rt`, `hp_i128_mod_rt`, `hp_mod_i_rt`, `hp_div_i_rt`, `hp_div_f_rt`, `hp_val_to_int_rt`, `hp_cleanup_mark_rt`, `hp_cleanup_pop_to_rt`.
- **RC / Cleanup / Regions / GC / Weak / Box**:
  `hp_val_rc_inc`, `hp_val_rc_dec`, `hp_val_free`, `hp_rc_inc`, `hp_rc_dec`, `hp_assign_hval`, `hp_assign_ptr`, `hp_arg_keep_hval`, `hp_arg_keep_ptr`, `hp_move_ptr`, `hp_move_hval`, `hp_cleanup_register_hval`, `hp_cleanup_register_ptr`, `hp_cleanup_register_box`, `hp_cleanup_register_region`, `hp_cleanup_pop_to_slow`, `hp_region_begin`, `hp_region_reset`, `hp_region_end`, `hp_region_arr_scalars`, `hp_region_str_copy`, `hp_gc_register`, `hp_gc_visit`, `hp_gc_collect_now`, `hp_weak_assign`, `hp_weak_get`, `hp_weak_free`, `hp_weak_invalidate`, `hp_box_new`, `hp_box_retain`, `hp_box_free`.
- **Strings**:
  `hp_str_lit`, `hp_str_new`, `hp_str_cstr`, `hp_str_copy`, `hp_str_free`, `hp_str_eq`, `hp_str_cmp`, `hp_str_concat2`, `hp_str_concat_n`, `hp_str_concat_v`, `hp_str_join_v`, `hp_str_append_v`, `hp_str_slice`, `hp_str_char_at`, `hp_str_len`, `hp_str_index`, `hp_str_from_int`, `hp_str_from_double`, `hp_str_from_bool`, `hp_str_to_int`, `hp_str_to_double`, `hp_i128_to_str`, `hp_str_to_i128`, `hp_of_i128_str`.
- **Dynamic Values & Operators**:
  `hp_val_to_str`, `hp_val_to_int_slow`, `hp_val_to_float`, `hp_val_to_bool`, `hp_val_to_arr`, `hp_val_clone_v`, `hp_val_eq`, `hp_val_cmp`, `hp_tag`, `hp_add`, `hp_sub`, `hp_mul`, `hpbi_scalar_sub`, `hpbi_scalar_mul`, `hpbi_scalar_binop`, `hp_divv`, `hp_streq`, `hp_ident_eq`, `hp_lt`, `hp_gt`, `hp_le`, `hp_ge`, `hp_cmp`, `hp_mod`, `hp_pow_i`, `hp_powv`, `hp_nullcoal`, `hp_match_any`, `hp_match_no_default`.
- **Arrays & Foreach**:
  `hp_arr_new`, `hp_arr_of`, `hp_arr_of_take`, `hp_map_of`, `hp_map_of_take`, `hp_arr_clone`, `hp_arr_cow`, `hp_arr_push`, `hp_arr_push_take`, `hp_arr_push_v`, `hp_arr_push_v_take`, `hp_arr_push_vv`, `hp_arr_push_vv_take`, `hp_arr_push_owner`, `hp_arr_push_hval_owner`, `hp_arr_push_owner_take`, `hp_arr_push_hval_owner_take`, `hp_arr_get`, `hp_arr_get_unchecked`, `hp_arr_take`, `hp_arr_get_v`, `hp_arr_set`, `hp_arr_set_v`, `hp_arr_set_take`, `hp_arr_set_v_take`, `hp_arr_set_owner`, `hp_arr_set_hval_owner`, `hp_arr_set_owner_take`, `hp_arr_set_hval_owner_take`, `hp_arr_path_set_owner_take`, `hp_arr_path_set_hval_owner_take`, `hp_arr_path_push_owner_take`, `hp_arr_path_push_hval_owner_take`, `hp_arr_unset`, `hp_arr_unset_owner`, `hp_arr_unset_hval_owner`, `hp_arr_len`, `hp_arr_slice`, `hp_arr_free`, `hp_arr_iter`, `hp_map_iter`, `hp_val_iter`, `hp_str_iter`, `hp_foreach_next`.
- **Exceptions & Closures**:
  `hp_try_run`, `hp_throw`, `hp_throw_str`, `hp_exception_msg`, `hpclosure_new`, `hpclosure_free`, `hp_of_clo`, `hp_closure_env`, `hp_closure_call`, `hp_closure_call_arr`, `hp_call_value`.
- **Builtins & Typed Fast-Path Twins**:
  - 558 generic `hpbi_<name>(hval ...)` symbols (see `hphp_rt.h` & `hphp_ext.h`; note aliases: `print`->`hpbi_print_color`, `println`->`hpbi_println_color`, `input`->`hpbi_readline_color`, `date`->`hpbi_date2`, `json_encode`/`json_encode_pretty`->`hpbi_json_encode2`, `json_decode`->`hpbi_json_decode2`, `exec`->`hpbi_exec_call`).
  - 60 unboxed typed fast-path twins `hp_<name>_t(int64_t / hstr* ...)` (see `hphp_modules.h` & `codegen.c` `T[]` table).
