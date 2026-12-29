# Changelog

What changed for people who use HolyPHP. One section per released version,
newest first. Work that is not released yet goes under `## Unreleased`;
`scripts/ship.sh` renames that heading to the version it releases.

Write entries for users, not for the commit log: what they can do now, what
behaves differently, what they have to change.

## Unreleased

## 3.0.2 — 2026-12-29

- **Full `Exception` Subclass Inheritance:**
  - Lazily synthesizes the built-in `__HphpExceptionBase` base class whenever a program declares `class Sub extends Exception`, providing `$message`, `$code`, `__construct(string $message = "", int $code = 0)`, `getMessage(): string`, and `getCode(): int` out of the box (including empty subclasses, multi-level hierarchies, `parent::__construct(...)`, and custom method overrides).
  - Updated `Exception::getMessage()` / `Exception::getCode()` lowering to dispatch polymorphically on `__HphpExceptionBase` instances (calling `_virt` on overrides) and fall back cleanly for plain/unthrown `new Exception(...)` values.
  - Zero code size overhead for programs that do not extend `Exception`.

## 3.0.1 — 2026-12-29

- **Pure-HolyPHP UDP DNS Resolver (`hphp pkg search`):**
  - Added an RFC-1035 IPv4 A-record resolver in `src/runtime/hp_rt.hphp` (reading `/etc/resolv.conf` with `1.1.1.1` fallback and 3s `poll` timeout) plus `SOCK_DGRAM` / `readlink` syscall support, so `hphp pkg search` and HTTP requests work against hostnames natively without libc DNS.
- **Runtime & Stdlib Fixes:**
  - `http_request()` now parses the HTTP status line and returns `["status" => int, "body" => string]` (`http_get()`/`http_post()` continue returning the raw response body string).
  - Added `printf()` via shared `hp_sprintf_raw()` (respects `ob_start()` and returns the byte count written).
  - Added `stat()` and `lstat()` sharing `hp_stat_buf_to_arr()` with `fstat()`.
  - Fixed nested copy-on-write `unset($a["k1"]["k2"])` via `hp_arr_path_unset_owner()` / `hp_arr_path_unset_hval_owner()`.
  - Preserved the IEEE-754 sign bit for `-0.0` in `hp_parse_float_raw()` and skipped `neg_f` constant folding at `0.0` in `src/hphp/middle/opt.hphp`.
- **Compiler, OOP & Exception Fixes:**
  - Allowed `class Sub extends Exception` with subtype assignability to `Exception` and inherited `getMessage()` dispatch.
  - Fixed multi-`catch` dispatch without fallthrough (with `hp_throw` rethrow on unmatched types) and fixed `lower_emit_is_class_or_sub()` to match exact base-class instances as well as subclasses.
  - Fixed static property writes (`ClassName::prop` / `self::prop`) and rejected assignments to `const` class constants.
  - Fixed short-circuit evaluation for `??=` on array-index and object-field targets.
- **Bundling & `mail` Library:**
  - Added `ide` and `mail` to `CORE_LIBS` in the embedded `HPHPRT01` standalone bundle (`lib=18`), added `mail`/`mathx`/`webstream` to `pkg_is_known_official_name()`, and changed `mail_send()`'s `$headers` parameter to `mixed $headers = null` so map literals type-check cleanly.

## 3.0.0 — 2026-12-29

- **Built-in Native Linkers (Zero External `ld`, Zero `binutils`, Zero MinGW):**
  - Added the built-in static W^X **ELF64 x86-64 linker** (`src/hphp/backend/elf_link.hphp`) for Linux executables (no GNU `ld`, no `binutils`, no `libc6-dev` required).
  - Added the built-in **PE32+ x86-64 linker** (`src/hphp/backend/pe_link.hphp`) for Windows executables (no MinGW, no GCC, no external linker required).
- **Pure-HolyPHP Zero-C11 Runtimes on Linux & Windows:**
  - Pure-HolyPHP zero-C11 / zero-`libc` Linux runtime (`src/runtime/linux_x86_64.hphp`, `src/runtime/hp_rt.hphp`) is the sole runtime on Linux.
  - Pure-HolyPHP zero-C11 / zero-`msvcrt` Windows x86-64 runtime (`src/runtime/win64_x86_64.hphp`) is the sole runtime on Windows, importing strictly `KERNEL32.dll`, `ADVAPI32.dll`, and `WS2_32.dll`.
  - Both Linux (3-stage) and Windows (2-stage under Wine) achieve bit-for-bit deterministic self-hosting fixed points.
- **Complete Removal of Legacy C11 Compiler & Runtime:**
  - Deleted `src/hphpc/`, `third_party/`, `src/hp_btree.c`, `build-runtime*.sh`, `build-asan.sh`, `genembed.c`, and `genext.js` — zero `.c`/`.h` files remain under `src/`.
  - Removed `--c-rt` / `--legacy-c-rt` (now exits with a clear removal message), `HPHP_C_RT`, `HPHP_RT_DIR`, `HPHP_LD`, and `--asan` from `tests/run.sh`.
- **Native `chmod` Syscall & `round()` Precision Fix:**
  - Replaced the `/bin/chmod` subprocess in `cache_chmod_exec()` with the native `chmod` syscall (`hpbi_chmod` / `LinuxSys::CHMOD = 90`).
  - Fixed `hpbi_round()` IEEE-754 decimal halfway rounding (e.g. `round(2.345, 2) === 2.35`) and sign preservation for negative values.
- **Full Stock PHP Standard Library Parity (Milestones 1–4) & Layered Config:**
  - Includes all Milestones 1–4 standard library additions (procedural stock PHP parity across all 27 loaded extensions) and the layered YAML package config system (`hphp config init|path`, bundled `mail` core library).

- **Native Freestanding & Pure-HolyPHP Runtime:**
  - The self-hosted compiler can build restricted Linux x86-64 programs with `build --freestanding` without linking the C runtime or libc, including `linux_syscall0..6`, `str_data_ptr`, bare-metal MMIO/port/CPU ops, `#[packed]` structs, and a pure-HolyPHP runtime foundation under `src/runtime/`.
  - The C freestanding backend checks supported integer `//@ in` and `//@ out` contracts and rejects unproved obligations.
- **Stock PHP Standard Library — Milestone 4 (335 new built-ins, zero external libraries):**
  - Completes **100% of procedural stock PHP** across all 27 function-bearing loaded extensions (**1,195/1,196 = 99.92%**; 26/27 extensions at 100%, sole remaining entry is PHP 8.4's namespaced alias `Dom\import_simplexml`).
  - Added full **`curl` (35/35)** (pure C11 HTTP/1.1 client over POSIX TCP sockets + multi/share handle APIs), **`openssl` (64/64)** (pure C11 AES-128/192/256 ECB/CBC/CTR/GCM, `openssl_digest`, `openssl_pbkdf2`, PEM key/CSR/X.509/PKCS12/PKCS7/CMS/SPKI APIs, `openssl_sign`/`verify`, envelope encryption), **`mysqli` (106/106)** (pure C11 MySQL wire protocol v10 client + prepared-statement interpolation + `mysqli_fetch_*` + diagnostics), and **`PDO` (1/1)** (`pdo_drivers()`).
  - Added remaining **`Core` (62/62, +44)** (runtime constant table, error/exception handler stacks, `clone`, `get_class`, `class_alias`, `get_extension_funcs`, introspection), **`SPL` (15/15, +11)** (autoload stack, `iterator_apply`, `spl_classes`), **`posix` (41/41, +21)** (real POSIX syscalls + `passwd`/`group` arrays), **`Zend OPcache` (8/8)**, and **`standard` (545/545, +45)** (array internal cursor synced via `hp_arr_cursor_hook`, custom-comparator array ops, `call_user_func`, pure C11 `crypt` `$1$`/`$5$`/`$6$`, `strptime`, `nl_langinfo`, `hebrev`, DNS/`net_get_interfaces`, `assert`, `debug_zval_dump`).
- **Stock PHP Standard Library — Milestone 3 (241 new built-ins, zero external libraries):**
  - Brings 7 more stock PHP extensions to 100% parity (**17/17 extensions, 317/317 functions** total) plus `dom_import_simplexml` and 134 `standard` functions (**500/545, 91.7%**).
  - Added full **`xml` (22/22)** (pure C11 streaming XML 1.0 parser, namespaces, `xml_parse_into_struct`, error reporting), **`xmlwriter` (42/42)** (memory + URI output, indentation, namespaces, CDATA, PI, comments, DTD), **`SimpleXML` (3/3)** + **`dom_import_simplexml` (1)** (recursive-descent tree builder with DOM round-trip), and **`libxml` (8/8)** (internal error buffer & entity loader state).
  - Added full **`fileinfo` (6/6)** (pure C11 magic-byte MIME detector), **`tokenizer` (2/2)** (pure C11 PHP/HolyPHP lexer + `token_name`), and **`session` (23/23)** (file-backed session lifecycle with `serialize`/`unserialize`, cookie params, regeneration, GC, and custom handler hooks).
  - Added **134 `standard` functions** across HTTP headers/cookies/OB status, streams & sockets (`stream_context_*`, `stream_wrapper_*`, `stream_filter_*`, `stream_copy_to_stream`, `stream_get_contents`/`line`/`meta_data`, `stream_socket_pair`/`select`/`shutdown`/`recvfrom`/`sendto`, `fsockopen`/`pfsockopen`, `get_headers`), image parsers (`getimagesize*`, `image_type_to_*`), HTML/code helpers (`get_html_translation_table`, `get_meta_tags`, `php_strip_whitespace`, `highlight_*`, `show_source`), pipes/sync/password/format (`popen`/`pclose`, `system`, `fsync`/`fdatasync`, `password_get_info`/`needs_rehash`/`algos`, `sscanf`/`fscanf`, `fprintf`/`vfprintf`, `call_user_func_array`), and INI/net/syslog/locale/runtime utilities.
  - Saved CLI `argv` in `hp_saved_argv` inside `src/hphpc/runtime/hphp_rt.c` so `getopt()` works identically in Stage-0 and standalone native builds.
- **Stock PHP Standard Library — Milestone 2 (108 new built-ins, zero external libraries):**
  - Brings 5 more stock PHP extensions to 100% parity (10/10 extensions, 211/211 functions total alongside `ctype`, `json`, `random`, `filter`, and `hash`).
  - Added full **`zlib` (30/30)** with pure C11 RFC 1950/1951/1952 DEFLATE inflate (stored + fixed + dynamic Huffman) and LZ77 fixed-Huffman deflate, Adler-32, CRC-32, `gz*` file I/O, streaming `deflate_*`/`inflate_*`, `ob_gzhandler`, and `zlib_get_coding_type` (zero `-lz` dependency).
  - Added full **`date` (48/48, +31)** including `DateTime`/Immutable/`DateInterval`/`DateTimeZone` handle APIs and NOAA solar sunrise/sunset/sun_info calculations.
  - Added full **`iconv` (10/10)** with pure C11 `UTF-8`, `ASCII`, `ISO-8859-1`, `Windows-1252`, `UTF-16LE/BE`, and `UTF-32LE/BE` transcoding (`//IGNORE`/`//TRANSLIT`) plus RFC 2047 MIME header encode/decode (zero `-liconv` dependency).
  - Added remaining **`mbstring` (65/65, +35)** including encoding/info settings, `mb_convert_encoding`/`mb_convert_variables`, MIME header encode/decode, numeric entities, kana conversion, `mb_parse_str`, `mb_strrichr`, `mb_send_mail`, and `mb_ereg*`/`mb_split` (14 functions).
  - Added remaining **`pcre` (11/11, +2)**: `preg_replace_callback` and `preg_replace_callback_array`.
  - Fixed Stage-0 `cg_visit_expr()` in `src/hphpc/codegen.c` to walk `e->u.map.keys` / `e->u.map.vals` for `EX_ARRAY_LIT` map literals containing closures.
- **Stock PHP Standard Library — Milestone 1 (245 new built-ins):**
  - Added full `ctype` (11/11), `json` (`json_validate`, `json_last_error`, `json_last_error_msg`), `random` (`mt_getrandmax`, `getrandmax`), `filter` (7/7), and `hash` (12/12 incl. built-in SHA-384, SHA-512, streaming contexts, `hash_pbkdf2`, and `hash_hkdf`).
  - Added core `standard` functions across strings/encoding (`htmlspecialchars_decode`, `addslashes`/`stripslashes`, `addcslashes`/`stripcslashes`, `quotemeta`, `str_rot13`, `strspn`/`strcspn`, `strpbrk`, `strrchr`, `strtok`, `substr_compare`, `strnatcmp`/`strnatcasecmp`, `count_chars`, `soundex`, `metaphone`, `quoted_printable_*`, `convert_uu*`, `escapeshell*`, `vprintf`), math (`sinh`/`cosh`/`tanh`/`asinh`/`acosh`/`atanh`, `expm1`, `log1p`, `fpow`, `gettimeofday`), arrays/types/net/binary (`array_first`/`array_last`, `key_exists`, `arsort`, `natsort`/`natcasesort`, `array_merge_recursive`, `array_replace_recursive`, `is_long`/`is_double`/`is_object`/`is_callable`/`is_iterable`/`is_countable`/`is_resource`, `version_compare`, `uniqid`, `ip2long`/`long2ip`, `inet_pton`/`inet_ntop`, `pack`/`unpack`), filesystem/CSV/INI (`opendir`/`readdir`/`rewinddir`/`closedir`, `chdir`, `readfile`, `rewind`, `fseek`/`ftell`/`fflush`/`ftruncate`/`fstat`/`flock`/`fputs`/`fpassthru`/`tmpfile`, `fputcsv`/`fgetcsv`, `fnmatch`, `stat`/`lstat`/`file*`/`is_writeable`/`is_executable`/`is_link`, `chmod`, `disk_*`, `readlink`/`symlink`/`link`, `umask`, `md5_file`/`sha1_file`, `parse_ini_*`, `gethostname`/`getmy*`), output buffering (`ob_start`..`ob_list_handlers` capturing `echo`/`print`/`printf`), errors (`error_get_last`, `error_clear_last`, `error_log`, `trigger_error`), and INI (`ini_get`/`ini_set`/`ini_restore`/`ini_parse_quantity`).
  - Added UTF-8 `mbstring` core (30 functions), `date` core (12 functions), `posix` core (20 functions), and `Core`/`SPL`/`pcre` helpers (15 functions).
  - Documented the full 1,196-function stock PHP roadmap in `docs/PHP_STDLIB_ROADMAP.md`.
- **Layered YAML Package Config System & Bundled `mail` Library:**
  - Added `pkg_config_get()`, `pkg_config_all()`, and `pkg_config_path()` resolving `HPHP_<PKG>_<KEY>` env > `config/<pkg>.local.yaml` > `config/<pkg>.yaml` > `~/.config/hphp/packages/<pkg>.yaml` > `packages/lib/<pkg>/config.default.yaml` with `${ENV_VAR}` expansion.
  - Added `hphp config init <pkg> [--global] [--force]` (auto-adding `config/*.local.yaml` to `.gitignore`) and `hphp config path <pkg> [--global]`.
  - Added bundled core library `mail` (`import "mail";` — `MailMessage`, `Mailer::fromConfig()`, `mail_send()`) and global `mail()` supporting `log`/`file`, `sendmail`, and `smtp` drivers.
- **Self-Hosted Compiler Fix:**
  - Updated `lower_builtin_min_args()` / `lower_builtin_max_args()` in `src/hphp/middle/lower.hphp` to fall back to `bi_lookup($name)->c_min_args` / `c_max_args`, enabling automatic `hp_null` optional-arg padding for all registered builtins.
  - Added `unsigned long: hp_of_int` to the `hv()` `_Generic` macro in `src/hphpc/runtime/hphp_rt.h`.

## 2.5.0 — 2026-12-21

- **Self-Hosted Native x86-64 Compiler (`-O3` & Codegen Upgrades):**
  - Added `-O3` optimization level (`hphp build -O3` / `HPHP_OPT=-O3`) with leaf-only expanded inlining, 4× counted-loop unrolling for raw/field loads, large-function single-def Mem2Reg & demanded-bits, dominator-based non-null raw pointer propagation, and redundant mask folding.
  - Added `u16_at`/`u32_at` (`load.u16`/`load.u32` IR + `movzwq` encoding) with constant-index `disp` folding, linear-scan regalloc copy-affinity hints and `i32` constant rematerialization, plus optional `HPHP_LD_EXTRA` linker flags.
- **SQLite 3.54.1, Pure B-Tree Driver & Streaming WAL Checkpointing:**
  - Upgraded vendored stock SQLite amalgamation to **3.54.1** and rewrote `src/hp_btree.c` to use pure `sqlite3Btree*` read cursor APIs (`bt_seek_slot`, `bt_fetch_slot`, `bt_check_tail_parity`).
  - Added 2 MiB THP-backed `PCACHE2` page cache slab (`sqlite_configure_cache`, `sqlite_drop_os_cache`), streaming async WAL checkpointing (`sync_file_range` + `posix_fadvise(DONTNEED)`), and LTO/PGO runtime build support in `scripts/build-runtime.sh`.
- **`io_uring` Zero-Copy, Runtime Fast Paths & Stage-0 Bootstrap:**
  - Hardened `HPHP_RECV_ZEROCOPY=1` with sentinel RC + deferred-free drain and single-syscall `io_uring` taskrun batching.
  - Added fused HTTP/JWT/JSON/UTC/StringBuilder fast paths (`http_parse_req`, `jwt_auth_range`, `json_parse_post_body`, `utc_now_iso`, `sb_utc_now`, `sb_reset`, `sb_http_header`, `mlock_hot_text`).
  - Replaced Stage-0 C compiler O(N²) string interner with an 8192-bucket hash table and fixed GCC 13+ `-Wint-conversion` on bitwise NOT for dramatically faster clean-box bootstrapping.
  - Added source-only `hphp-12-dollar/` high-throughput reference server.

## 2.4.0 — 2026-12-20

- **HolyUI 1.2.0 — Cursors, Themes, and Cross-Platform CSS:**
  - Added cross-platform cursor support via `$node->setCursor(Cursor::...)` and `ui_cursor()` on both Linux (GTK 3) and Windows (Win32), supporting `DEFAULT`, `HAND`/`POINTER`, `TEXT`, `WAIT`, `PROGRESS`, `CROSSHAIR`, `MOVE`, `NOT_ALLOWED`, and all resize cursors (`EW_RESIZE`, `NS_RESIZE`, `NESW_RESIZE`, `NWSE_RESIZE`, `COL_RESIZE`, `ROW_RESIZE`, etc.).
  - Organized HolyUI styling into three layers: **Barebones** (minimal neutral controls as the default, without automatic primary button highlighting), **Themes** (`Theme::BAREBONES`, `Theme::NATIVE`, `Theme::STUDIO`, `Theme::LIGHT`, `Theme::DARK` via `$app->setTheme(...)`), and **Custom CSS** (`$app->addStylesheet("style.css")` / `$app->addCss(...)`).
  - Added JavaFX-inspired node styling (`setId`, `addStyleClass`, `removeStyleClass`, `hasStyleClass`, `setStyle`, `getComputedStyle`) and a cross-platform CSS engine supporting type, `#id`, `.class`, compound, descendant, child (`>`), and comma-separated selectors plus `:hover`, `:focus`, `:active`, `:disabled`, and `:checked` pseudo-classes.
  - Added `ui_css()` and `ui_class()` runtime builtins and fixed initialization of class `const` / static fields (including keyword names like `DEFAULT`) in the native compiler.

## 2.3.0 — 2026-12-20

- HolyUI 1.1.0 brings native GTK 3 windows to Linux alongside Win32. Run `hphp install holyui` to use Stage, Scene, VBox, HBox, Button, Label, TextField, CheckBox and ProgressBar.
- The old ui package has been removed. Applications using App factories need to migrate to the new scene graph. See [the migration guide](https://hphp.ch/libraries/holyui/#documentation).
- The standalone Linux compiler recognizes the reviewed HolyUI 1.1.0 archive as official. Layout and event tests run without a display.

## 2.2.0 — 2026-12-15

- **Live interactive terminal I/O (`input()`, `readline()`, `hphp run`):**
  Fixed `hpbi_passthru()` buffering child stdout through a 4 KB pipe (`popen`
  + `fread`) inside `cli_spawn_wait()` and `util_exec_inherit()`, which
  previously hid all prompts printed before `input()` / `readline()` until the
  program exited. Programs run via `hphp run`, `hphp dev`, `hphp <file>`, and
  `hphp test` now inherit the terminal's `stdin`/`stdout`/`stderr` directly with
  immediate prompt output and full PTY fidelity.
- **Interactive `hphp create` & `/dev/stdin` `fgets()` fix:**
  Added non-regular-file / TTY / pipe detection (`unbuffered` flag via
  `isatty()` / `fstat()` on POSIX and `_isatty()` / `GetFileType()` on Windows)
  in `hpbi_fopen()`, bypassing the 64 KB `fread()` block reader on interactive
  streams so `fgets()` returns immediately on every newline instead of hanging
  on `/dev/stdin` or pipes (`fread()` on unbuffered streams also uses a single
  non-blocking read chunk instead of looping for the full byte count).
- **`fflush(stdout)` & arbitrarily long line input before stdin reads:**
  Flushed `stdout` unconditionally before every stdin read in `hpbi_readline()`,
  `hpbi_readline_color()`, `hpbi_fgetc()`, and unbuffered `hp_fgets_slow()` /
  `hpbi_fread()`, and added dynamic buffer fallback for interactive lines over
  4 KB. Also updated `proj_ask()` in `hphp create` to print prompts inline.
- **Zero-argument `input()` and `readline()`:**
  Allowed calling `input()` (0–2 arguments) and `readline()` (0–1 arguments)
  after `print()`/`echo`, matching expected CLI and PHP ergonomics.
- **JSON decode memory-leak fix & Linux installer cleanup:**
  Switched `jp_value()` in `json_decode()` to transfer ownership cleanly with
  `hp_arr_set_take()` / `hp_arr_push_take()` (eliminating container/key leaks
  with flat RSS across 100k nested decodes), updated `packaging/linux/common-install-wizard.sh`
  to check `ld` (`binutils`) and `libc6-dev` instead of GCC, and added the
  real-PTY interactive regression suite (`scripts/test-interactive.py`).
- **Size-class object freelists & lazy/ephemeral cycle GC:** Added bounded
  size-class LIFO freelists (`<=64B` to `<=256B`, ST globals and thread-local
  MT slabs with automatic thread-exit drain) behind `hp_obj_new_fast()`, and
  replaced eager per-object GC node allocation with a zero-alloc lazy/ephemeral
  cycle collector that tracks only shared-decrement suspects. Also exported
  unboxed `[float]` runtime helpers (`hp_arr_get_f_t`, `hp_arr_set_owner_f_t`)
  and safe `iarr` fast-path bridge helpers.
- **Inline math intrinsics, `iarr` fast paths & direct constructor lowering:**
  Inlined `floatval()`, `intval()`, `sqrt()`, and `abs()` directly to x86-64
  `cvtsi2sd`/`cvttsd2si`/`sqrtsd`/`andpd`/branchless-int instructions; lowered
  safe `iarr_get()`/`iarr_set()` to LICM-hoistable base/capacity pointers with
  a single unsigned bounds check (`ult.i`) and indexed load/store; lowered
  typed `[float]` reads/writes to unboxed helpers; inlined `hval === null` tag
  checks; and emitted direct field-init moves in `hp_obj_new_fast()`
  constructors without redundant cleanup registrations or RC bounces.
- **XMM float register allocation, LICM, constructor inlining & 2.3x faster
  self-compilation:** Raised Mem2Reg promotion caps and added diamond-alloca
  and entry-store forwarding, switched XMM moves to full-register `movapd`,
  replaced interval-smeared call clobbers with exact per-block live masks,
  moved div-by-zero throw stubs out of hot loops, added inner-to-outer pure
  call LICM and SIB/GEP address folding, enabled constructor and small-method
  inlining with cross-block dead cleanup elision, and replaced per-function
  encoder/optimizer allocations with reusable `iarr` pools — cutting full
  self-host compilation from `34.9s` to `15.1s` (2.3x faster).
- **Borrow-checker fix for multiple `&` reference parameters:** Fixed a false
  positive (`conflicting borrows ... in one expression`) when passing distinct
  local variables to functions taking two or more `&` by-ref parameters (for
  example `mult_atav($n, $u, $v, $tmp)`), while continuing to reject genuine
  aliasing conflicts (`f($x, $x)`).
- **8-benchmark Benchmarks Game / Rust comparison wins:** On the 8-benchmark
  suite (`nbody`, `spectral-norm`, `mandelbrot`, `fannkuch-redux`,
  `binary-trees`, `prime-sieve`, `dijkstra`, `json-parse-agg`), HolyPHP is now
  **1.55x faster overall** than 2.1.0 (`binary-trees` **3.94x** faster with
  **26% lower peak RSS**, `nbody` **2.24x**, `mandelbrot` **2.02x** within
  1.11x of Rust `-O3`, `fannkuch-redux` **1.73x**), beating legacy C+GCC by
  **1.21x** and Rust `-O0` by **2.58x** geomean while compiling **4.45x faster**
  than Rust `-O3`.

## 2.1.0 — 2026-12-11

- **Adaptive Radix / pdqsort / SWAR sorting engine:** Replaced `qsort()` in
  `sort()`, `rsort()`, `asort()`, `ksort()`, and `krsort()` with a specialized
  radix sort, pattern-defeating quicksort (pdqsort), and SWAR string-key sort
  with pre-sorted/reverse-sorted fast paths. Fixes 64-bit integer comparison
  precision loss and stale map lookups after `asort()`/`ksort()`/`krsort()`,
  delivering 17x–198x speedups over the old runtime (and 1.5x–8.7x faster than
  Rust `-O3` on random ints, floats, strings, and low-cardinality inputs).
- **SSE2 SwissTable maps, small-object freelists, and fast I/O:** Upgraded
  associative arrays to an SSE2 SwissTable hash table, added small-object
  freelists for strings and heap allocations, introduced a 64 KB SSE2 buffered
  `fgets()` fast path, and optimized `strpos()`, `substr()`, `round()`, and
  numeric parsing (speeding up 1BRC by 3.2x and Borrow/RC by 3.6x).
- **Native x86-64 compiler optimizations:** Added tail-recursion elimination
  (TRE), stronger LICM and scalar/loop optimizations, leaf frame-pointer
  elision, loop-header alignment, and tighter x86-64 register allocation and
  instruction encoding — beating `rustc 1.93.1 -C opt-level=3` on 5/6 core
  workloads (recursive `fib(38)`, 100M integer loops, Borrow/RC, String/Region,
  and sorting) while compiling 3.6x–5.5x faster.
- **7 stability, sanitizer, and memory-leak fixes:**
  - Cyclic class inheritance now reports a clean compile-time error instead of
    hanging.
  - `break`/`continue` out of nested `try/finally` blocks now executes all
    enclosing `finally` blocks cleanly.
  - Eliminated memory leaks in `preg_*`, `sprintf()`/`wordwrap()`, and
    object/closure cycle collection (flat `+0.00 MiB` RSS across all 9
    long-running ownership loops).
  - Fixed a SwissTable `unset()` memory-safety edge case and replaced a
    non-thread-safe static buffer in `levenshtein()` with stack-local storage
    (0 ASan/UBSan/LSan errors).
- **`<?hphp` opening tag:** Added support for the `<?hphp` opening tag
  (case-insensitive, requiring whitespace/newline/EOF) alongside `<?php`, `<?`,
  `<?=`, and `?>` in both the self-hosted and C bootstrap lexers, formatter,
  LSP, and VS Code grammar.
- **Lean core bundled libraries & embedded builtin docs:** Standalone `hphp`
  binaries now embed the lean core library set (`testing`, `cli`, `http`,
  `dotenv`, `sqlite`, `async`, `thread`, `websocket`, `html`) plus the full
  embedded builtin documentation index (`docs/builtins.tsv`, 624 entries),
  shrinking the bundle by ~559 KB while keeping the remaining official libraries
  one command away via `hphp install <name>`.
- **Full CLI, formatter, docs, diagnostics & manpage:** Added `-O0`/`-O1`/`-O2`,
  `--release`/`--debug`, `--no-cache`, `--verbose`, `--time`,
  `--diag=rich|compact|quiet|json`, `--strict`, `--emit=ir|asm`, `--watch`, and
  new subcommands `hphp help [cmd|topic]`, `hphp doc <name>|--search <q>`,
  `hphp doctor`, `hphp fmt [file|dir] [--check] [--write]`, and `hphp lsp`,
  plus a complete `man hphp` manual page (`/usr/share/man/man1/hphp.1.gz`).
- **37 new PHP 8 standard library builtins (595 total) & 7 compatibility fixes:**
  Added `array_diff_key`, `array_intersect_key`, `array_diff_assoc`,
  `array_intersect_assoc`, `array_count_values`, `array_is_list`, `array_find`,
  `array_find_key`, `array_any`, `array_all`, `array_change_key_case`,
  `array_rand`, `stripos`, `strrpos`, `strripos`, `str_ireplace`,
  `substr_replace`, `chunk_split`, `str_word_count`, `str_increment`,
  `str_decrement`, `stristr`, `strtr`, `preg_quote`, `str_getcsv`, `parse_str`
  (1-arg return and 2-arg out-param), `rawurlencode`, `rawurldecode`,
  `filemtime`, `tempnam`, `file`, `hash`, `clamp`, `fdiv`, `base_convert`,
  `get_debug_type`, and `is_scalar`; fixed PHP compatibility and leak paper-cuts
  in `http_build_query`, `array_chunk`, `array_pad`, `pathinfo`, `str_replace`
  (array search/replace), `mkdir`, and `glob`.
- **Native compiler-backed `hphp lsp` & VS Code extension 0.4.0:** Shipped a
  native LSP 3.17 server (`hphp lsp`) powered directly by the self-hosted
  compiler's parser, semantic analyzer, borrow checker, and formatter, along
  with the rebuilt VS Code extension `0.4.0` (`holyphp-0.4.0.vsix`) featuring
  method/class/builtin doc-comment hover, cross-file navigation, `<?hphp`
  highlighting, zero-dependency fallback LSP, and 108/108 passing tests.

## 2.0.0 — 2026-12-10

- **Self-hosted native x86-64 compiler (`src/hphp/`):** HolyPHP is now written
  and compiled in HolyPHP on Linux x86-64, emitting ELF64 object files directly
  and linking against prebuilt runtime archives — no GCC or GNU assembler (`as`)
  required when compiling user programs.
- **Standalone Linux binary:** The `hphp` binary embeds its prebuilt runtime
  archives and all 59 official bundled libraries directly inside the executable,
  so installing or copying `hphp` works out of the box with only `binutils`
  (`ld`) and `libc6-dev`.
- **3.4x–6.1x faster compilation and smaller binaries:** Compiling user programs
  skips C generation and GCC entirely (for example, `hello.hphp` compiles in
  ~61 ms to a 26 KB native executable).
- **Faster runtime performance:** Generated native x86-64 code runs faster than
  GCC `-O2` across all 7 compiler benchmark workloads while keeping 100%
  unchanged HolyPHP syntax, semantics, and all 558 built-in functions.
- **Bit-for-bit reproducible self-hosting bootstrap:** `scripts/build-selfhost.sh`
  bootstraps the full compiler to a bit-for-bit identical fixed point
  (`stage2 == stage3`) in ~6.3 seconds.

## 1.1.3 — 2026-12-04

- `hphp run`/`hphp build` without gcc installed now say "gcc was not found on
  PATH" and how to install it, instead of only "backend failed to produce an
  executable". Other backend failures point to `HPHP_VERBOSE=1`.

## 1.1.2 — 2026-12-03

- Uncaught runtime errors and exceptions (for example "Array index out of
  bounds") now say where they happened, in the same format as compiler errors:
  `error: …`, `--> file:line:col`, the source line and a caret. Without a
  terminal (or with `NO_COLOR`) it is one line, `file:line:col: error: …`. The
  old "PHP Fatal error:" prefix is gone.
- `isset($a[$i][$j])` no longer throws "Array index out of bounds" when an
  outer level (here `$a[$i]`) is missing; like PHP, it is simply `false`.

## 1.1.1 — 2026-12-03

- VS Code extension 0.3.4: picking a variable from the suggestions after typing
  `$meineVa` now gives `$meineVariable` instead of `$$meineVariable`.
- VS Code extension 0.3.5: saving a `.hphp` file re-checks the other open
  HolyPHP files, so a changed function signature in an imported file updates
  their errors without "Reload Window".
- `HPHP_VERBOSE=1` now preserves GCC diagnostics on Windows, so generated C
  compilation failures show their actual error instead of only reporting that
  the backend could not produce an executable.
- Nested array append assignments such as `$map["group"][] = $value` now compile
  and update the owning array with copy-on-write semantics.
- Promoted 50 libraries from the community registry to official bundled
  libraries shipped inside `hphp` (`ansi`, `base32`, `bitset`, `bloom`,
  `checksum`, `cipher`, `cliargs`, `collections`, `color`, `cron`, `csv`,
  `datetime`, `di`, `diff`, `envfile`, `event`, `format`, `fsm`, `fuzzy`,
  `glob`, `graph`, `heap`, `ini`, `jwt`, `lexer`, `logger`, `lru`, `markdown`,
  `password`, `plural`, `ratelimit`, `retry`, `ringbuffer`, `router`,
  `sanitize`, `semver`, `set`, `stats`, `str`, `table`, `template`, `test`,
  `toml`, `totp`, `trie`, `url`, `uuid`, `validate`, `xml`, `yaml`), bringing
  the compiler to 59 bundled libraries with full documentation pages and
  99.37% automated test coverage (every library >= 98%).
- Fixed four refcounting/memory bugs in exception handling, static method calls,
  and closures: `$e->getMessage()` and rethrowing inside `catch` no longer
  double-free the exception string, static method arguments are properly
  retained, and by-value heap captures reassigned inside closures no longer
  corrupt the closure environment.
- Turning numbers into strings (`"id" . $n`, `(string)$n`, `strval`) and the
  results of `json_encode`, `base64_encode`, `hash_hmac`, `number_format`,
  `realpath` and `password_hash` no longer pile up in memory for the whole
  run. They used to be kept forever and looked up one by one, so a long-running
  server got slower and bigger with every new value. A server handling 280k
  connections now answers about twice as many requests per second.
- `unset($list[2])` keeps the keys of the other elements, as in PHP. It used
  to move the last element into the gap, so `$list[2]` afterwards returned
  the old last element and a later `$list[2] = …` overwrote it.
- Maps that see many `unset()` and insert rounds (connection tables in a
  server) no longer slow down or hang on a lookup of a missing key. Copied
  maps, `array_shift`, `array_pop` and `array_unshift` keep fast key lookups.
- `(string)` on an `int` or `float` value compiles again. It failed in the C
  backend with an unknown function `hp_str_from_num`.
- `"text" . $number` and `echo $number` no longer leak memory. Each number
  glued into a string used to leave one unreleased copy behind; a server that
  writes `Content-Length: ` . $len for every reply grew without bound.
- `"x" . false` gives `"x"` as in PHP. It used to print `"x0"`.
- `$c = $s[$i]` on a string no longer leaks. Every byte read this way used
  to keep about 48 bytes alive, so a hand-written parser grew by megabytes
  per second. Reading single bytes also allocates nothing any more.
- `iarr_*` calls and `sb_json()` with `int` operands compile to direct calls
  without boxing every operand, and short `sb_put`/`sb_int` appends copy
  without a libc call. Using `iarr_*` no longer links the SQLite module.
- `arr_clear()` releases the elements it removes. A queue emptied with it
  used to keep every row it ever held.
- `hash_hmac('sha256', …)` and the JWT verifier are much faster: the key
  part is prepared once, no memory is allocated per call, and CPUs with
  SHA extensions use them. HMAC keys longer than 256 bytes are no longer
  cut off (they gave a wrong signature).
- A variable assigned in both arms of an `if`/`else` keeps a plain `int`,
  `float` or `bool` type when both arms store the same kind of value
  (`if ($a) { $lo = 1; } else { $lo = $x * 2; }`). It used to become a
  dynamic value, which made every later use slower. A later assignment of a
  different type to such a variable is now a compile error, as for any other
  `int` variable.

- `isset($object->items[$key])` now returns false for an absent integer index
  on a list property instead of throwing. String-byte temporaries used in
  comparisons are released, and `str_persist()` keeps its borrowed alias
  ownership when assigned back into an array.
- Added checked server-facing forms of SQLite, B-tree, epoll, and string-builder
  operations, plus bounds-checked byte and 64-bit reads from managed strings.
  Raw address accessors remain available inside unsafe code.

## 1.1.0 — 2026-11-20

- Array fixes found by running every documented builtin example:
  - `[1, "a" => true]` (plain values mixed with keys) lost entries; plain
    values now get the next integer key, as in PHP. `array(...)` with
    `key => value` parses too.
  - An array that gained a string key forgot its earlier integer keys
    (`$a[0] = 1; $a["k"] = 2; $a[0]` was null); values appended to a large
    map were not found by key.
  - `array_merge` renumbers integer keys instead of overwriting them;
    `isset($a["k"])` is false when the value is null.
  - `array_push` / `array_unshift` with several values, `array_splice` with a
    replacement, `array_filter` without a callback, `hrtime()` without an
    argument and `log($x, $base)` no longer fail to compile.
- `var_export` prints PHP syntax (and returns it with `var_export($v, true)`);
  `serialize` / `unserialize` use PHP's format instead of printing the value.
- `fgetc($fh)` reads from the file instead of the keyboard, and is `false` at
  the end; `sleep()` sleeps on Windows; `memory_get_usage()` reports the
  process's memory instead of 0; `date()` knows `D`, `l`, `M` and `F`;
  `sys_getloadavg()`, `php_sapi()` and `php_logo_guid()` exist.
- `echo "text\n";` no longer prints an empty line after the text: `echo` adds
  its line break only when the output does not already end with one.

- Package trust: official libraries (bundled with `hphp`) always install
  from the compiler, never from a registry, and no community package may use
  their names; the registry refuses to publish them too. Community packages
  (from a registry or a `.hpx` file) are reviewed before they are installed:
  `hphp install` shows where the package comes from, its author and what its
  code can do (shell commands, file writes, network, `unsafe`, FFI, ...), and
  installs only after `y`. Declining leaves `hphp.yaml` unchanged. Accepted
  packages are pinned by checksum in `hphp.lock` (with `trust:`), so later
  installs of the same archive do not ask again. `--trust` installs without
  asking (CI). `hphp deps` shows each package's trust level.
- `import` of an official library no longer picks up an outdated copy that
  was installed for the user earlier (`%APPDATA%/hphp/packages`); it always
  uses the library that ships with the compiler (a project's locked copy in
  `.hphp/packages/` still wins).
- Website: the menu on phones and small tablets is a fullscreen menu, with
  a quieter menu button.

- New bundled libraries (work offline, `import "<name>";` or
  `hphp install <name>`):
  - `testing`: assertions for `hphp test` (`equal`, `same`, `contains`,
    `near`, `count`, `throws`, ...) with readable failure messages; new
    projects use it in their tests.
  - `cli`: argument parsing (`--name=value`, flags, positionals), questions
    (`cli_ask`, `cli_confirm`, `cli_choose`), aligned tables, progress bars and
    colors.
  - `http`: HTTP/1.1 requests and responses, a router with `{param}` and
    `*` routes (404/405/500 handled), and `http_serve()` on the async loop.
  - `dotenv`: `.env` files and typed environment getters (`env`, `env_int`,
    `env_bool`, `env_required`).
- `==` on arrays now compares their key/value pairs, as in PHP. Before, two
  equal arrays compared unequal unless they were the same array.
- `foreach ($arr as $k => $v)` over an `array` that holds string keys gave a
  meaningless number as `$k`; it now gives the real key.
- Closures with class-typed parameters (`function(Request $r)`) and
  `$value as SomeClass` / `as int` on a dynamic value no longer fail to
  compile in the C backend.

- Projects: `hphp create` asks a few questions (name, template, description,
  author, license, strict memory safety, git) and creates a ready project
  from one of four templates: console, web server, library or empty. A
  project is described by `hphp.yaml`; its dependencies (`require`,
  `require-dev`, with constraints like `"^1.2"`, `"~1.2"` or
  `"path:../mylib"`) are installed into the project's own `.hphp/packages/`
  by `hphp install` and pinned with checksums in `hphp.lock`. New commands:
  `hphp install [pkg[@version]] [--dev]`, `hphp update [pkg]`,
  `hphp remove pkg`, `hphp deps` and `hphp test`; `hphp run`, `build` and
  `check` without a file use the project's entry. `hphp install <pkg>`
  outside a project still installs for your user. `hphp pkg pack/publish`
  accept `hphp.yaml` projects. See https://hphp.ch/pkg.html.
- `hphp run sub/app.hphp` (a source in a subfolder, without `-o`) failed with
  exit code 127 because the program was built relative to the compiler's work
  folder; it now runs.
- Installing a bundled library into a brand-new package home no longer fails
  with "cannot write .../cache/.embedded/...".

- Environment variables set with `putenv()` now remain valid after the input
  string leaves scope. Integer overflow for 64-bit and 128-bit arithmetic wraps
  without relying on signed-overflow undefined behavior. Top-level locals and
  fresh strings inserted by array-returning builtins are released at the right
  ownership boundary.
- Fixed unsafe pointer cleanup and immortal string literal handling. Builtin
  temporary release now respects borrowed results, and io_uring receive values
  remain stable after the ring reuses its buffer.
- Corrected borrow checking for empty by-value helper functions and covered
  repeated string transformations.
- In safety mode, loop-local scalar arrays and strings with confined uses now
  reuse an iteration arena, reducing per-iteration ownership bookkeeping.
- Method calls on concrete classes can borrow eligible arguments when every
  reachable override proves the parameter read-only and nonescaping. Method
  bodies now use the same local-region inference as free functions.
- The VS Code extension highlights custom function calls while keeping builtin
  calls in their dedicated syntax scope.

- The semantic checker now recovers with an error type when an invalid or partially parsed expression has no type, avoiding a compiler crash. `array_sum()` promotes to a float when summing integers would overflow.
- Array-list and string reads outside their bounds now raise catchable errors instead of returning an empty value or risking an invalid access. Missing map keys still return `null`.
- Canonical counted loops over a stable array avoid repeated index bounds checks when the compiler can prove the index stays in range. Other indexed reads keep their checks.
- Files can use `declare(enforce_memory_safety=1);` to make unsafe blocks and calls to builtins marked unsafe compile errors.
- Thread captures and channel payloads now move their source values; later use of a moved source is rejected. Immutable scalar and string captures can be shared, and the bundled `Thread` and `Pool` wrappers use statically checked `thread_callable` callbacks.
- Strings, arrays, closures, and class instances now release generated owners automatically; shared arrays detach on write. Object, array, and closure cycles are collected automatically, and `weak` class properties clear when their targets die.
- Fresh heap results used as binary-expression operands are released after the operation. Builtin heap results follow the owned-result default unless a known aliasing builtin returns an input value.
- Repeated string literals cache their handle per generated site, and cleanup registrations now append to a reusable per-thread buffer instead of allocating a node for every owner.
- New primitive type `i128`: a signed 128-bit integer backed by gcc
  `__int128`. It widens from `int`/`i8`..`i64` implicitly (in assignments,
  arguments, returns and mixed arithmetic, where the result stays `i128`) and
  narrows back only through an explicit `(int)` cast. All arithmetic,
  comparisons (`<=>` included), bit operations and shifts work, and
  `echo`/`.`/templates/`strval()`/`print_r()`/`var_dump()`/`json_encode()`
  print the full decimal value. Integer literals larger than the int64 range
  now get type `i128`. Integer division (`/`) and modulo (`%`) on `i128` stay
  128-bit and throw on zero; overflow wraps like `int`. Because the runtime's
  dynamic value holds 64 bits, storing an `i128` in an array, a map, a
  `mixed` slot or a closure is a compile error that asks for `(int)` or
  `strval()` instead of truncating silently. `docs/lang.html` documents the
  type and its limits.

- SQLite 3.46.1 is now built into the compiler: the pinned amalgamation is
  vendored under `third_party/sqlite/` (public domain, checksums and build
  options recorded there), compiled once per platform with the B-tree driver,
  and linked only into programs that call `sqlite_*` or `bt_*`. Both builtin
  families therefore work from a clean checkout on Linux and Windows with no
  system SQLite and no network access; `HPHP_SQLITE_LIB` still substitutes
  another archive. See `docs/lib-sqlite.html`.
- New `tests/positive/bt_cursor.hphp` exercises the B-tree cursor builtins
  (seek, record decoding, index counts, batched tail) against a 36 KiB
  committed fixture database.
- New `bash benchmarks/challenge/run.sh` builds the twelve-dollar challenge
  server with this compiler and runs its 42 acceptance checks in direct
  (io_uring) and classic mode on a small committed copy of the seed database.
  Both modes pass, so the SQLite and io_uring runtime modules are checked
  against a real application from a clean checkout.
- `sqlite_status()` now really returns its JSON text (its declaration said
  `int`), and `bt_read()` / `bt_count_range()` return the integer count /
  status they produce instead of being declared `bool`.
- New guide page `docs/guide/builtin-ownership.md`: a table of all 547
  builtins with the ownership contract of the result and the arguments
  (new value, borrowed, moved out, taken), plus the summary of the unsafe
  flags. The `ownership_*` test groups and the RSS loop checks live in
  `tests/` and are described in `tests/README.md`.
- Builtin ownership audit, misc: the string-builder and typed-int-array
  handles are documented as caller-owned (`sb_take`/`sb_discard`,
  `iarr_release`), `random_bytes()` returns a fresh binary string, and
  `sqlite_column_text()` is proved to copy out of SQLite's page memory (the
  string survives finalize/close). Programs that used `atomic_*`, `chan_*`,
  `mutex_*` or `barrier_*` now link on Windows: the compiler only looked for
  `hp_thr_` symbols when deciding whether to link the thread module.
- Builtin ownership audit, net: `parse_url()`/`http_build_query()` and the
  socket helpers return fresh values (the query builder and `stream_peer()`
  released their intermediate strings; `stream_peer()` leaked one per call),
  and the io_uring module now compiles on Windows: its stats printer
  referenced counters that only exist in the Linux ring build, so any program
  using a `stream_*`/`uring_*` builtin failed to link there.
- Builtin ownership audit, date: `date()` returns a fresh string whose
  intermediate buffer is released; `strtotime()`, `mktime()`, `checkdate()`
  and the clock builtins borrow their arguments and allocate nothing.
- Builtin ownership audit, regex: every `preg_*` call now frees its parsed
  pattern tree and (for `preg_match_all`) the per-match row, `preg_replace()`
  releases its output buffer, and `preg_split()` returns a copy of the subject
  when the pattern is invalid instead of aliasing it. A 20000-round regex loop
  stays flat.
- Builtin ownership audit, file/io: `file_get_contents()` releases its read
  buffer, `basename()` releases the intermediate string when it strips a
  suffix, `pathinfo()`/`is_writable()` no longer leave temporary strings
  behind, and `exec()` works again (the builtin had a two-argument C prototype
  but no implementation; both `exec($cmd)` and `exec($cmd, $out)` now run).
- Builtin ownership audit, JSON: the pretty printer returns a string whose
  intermediate buffer is released (it leaked the whole compact document per
  call), and the fast field readers are documented as borrowing the JSON text
  and returning a fresh value. `json_encode()`/`json_decode()` results belong
  to the caller.
- Builtin ownership audit, math: `srand()`/`mt_srand()` now really reset the
  sequence (the one-time time seed used to overwrite the first user seed),
  `lcg_value()` works (the builtin had no implementation, so any program using
  it failed to link), and `atan2()` accepts its documented two arguments
  instead of being declared as a one-argument builtin. Math builtins borrow
  their numbers and allocate nothing.

- Builtin ownership audit, arrays: `shuffle()` now mutates the array and
  returns `true` like PHP (it used to build a new array that the declared
  `bool` return threw away), and `array_splice()` removes the requested range
  from the source array instead of returning a copy and leaving the array
  unchanged. The array read builtins (`end`, `reset`, `max`, `min`,
  `array_search`, `array_key_*`) are documented as borrowing their array and
  elements.
- Builtin ownership audit, strings: `str_pad()` always returns a new string
  (it used to return its argument when no padding was needed), `strval()`,
  `ucfirst()`/`lcfirst()` on an empty string, `wordwrap(..., 0)` and
  `preg_replace()` with an invalid pattern now return copies instead of the
  caller's value. `str_replace()`, `nl2br()`, `htmlentities()`,
  `html_entity_decode()`, `strip_tags()`, `bin2hex()`, `hex2bin()`,
  `urlencode()`, `urldecode()`, `sprintf()`, `implode()` and `wordwrap()`
  build their result once and release the temporary buffer, so a 20000-round
  string loop no longer grows. `tests/rss.ps1` / `tests/rss.sh` check that.

- Every builtin that hands out a raw pointer, an opaque handle it later frees,
  or skips a bounds/type/initialisation check now carries the `unsafe` flag and
  says so on its documentation page: `str_free`, `arr_free`, `object_free`,
  `iarr_release`, `iarr_new_uninit`, `sb_discard`, `scope_end`,
  `bt_multi_payloads`, `bt_multi_release`, `bt_page_release`,
  `bt_payload_pin` and `bt_tail` joined the raw-memory group (42 flagged
  builtins in total). Safe code that calls one of them must wrap it in
  `unsafe { }`; the challenge benchmark already did so for the B-tree ones.
  `scripts/check-repo.sh` now fails when a `*_ptr`/`*_fast` builtin is not
  flagged or a flagged builtin's description does not mention `unsafe`.
- The vendored SQLite is compiled with `-O3` and without APIs HolyPHP does not
  expose (`SQLITE_OMIT_DEPRECATED`, `SQLITE_OMIT_DECLTYPE`,
  `SQLITE_OMIT_COMPILEOPTION_DIAGS`). Prepared-statement reads and inserts are
  4-8% faster in the new `benchmarks/sqlite/` micro benchmark; see
  `benchmarks/RESULTS.md`. A change to the SQLite flags now rebuilds the
  archive even when the sources are unchanged.

- Ordinary `new Class()` expressions now have the normal copyable class type; explicit `own Class` slots can still take a fresh instance.
- By-reference calls to mutating builtins are checked as one write, and separate scalar by-reference arguments no longer conflict merely because their storage is boxed.
- Closure escape diagnostics now distinguish values actually passed to a retaining callback from unrelated heap values, while keeping conservative borrow checks for unknown callbacks.
- The runtime now reports the same version as the compiler (`phpversion()`
  said 1.0.0 while `hphp --version` said 1.0.2).
- Reference counts use direct updates until a worker thread starts, then switch
  to synchronized updates; both paths share the same value representation.
- In `declare(enforce_memory_safety=1);` files, direct local array and string
  arguments passed only to proven read-only parameters skip the call-boundary
  retain/release pair; escaping or unknown uses keep normal ownership.
- The same borrow proof lets canonical counted loops keep array index checks
  out of the body when it passes the iterated array only to a proven borrower.
- Safety-mode functions can allocate non-escaping scalar-only array literals in
  a function-local arena; escaping or mutable arrays continue to use RC and COW.
- `tests/run.sh --asan` runs every test under AddressSanitizer,
  UndefinedBehaviorSanitizer and LeakSanitizer (Linux/WSL); the build side is
  `scripts/build-asan.sh`. The findings at the start of the memory-safety work
  are listed in `STATUS.md`.
- The io_uring/epoll transport and the SQLite binding are optional runtime
  modules now (`hphp_uring.c`, `hphp_sqlite.c`); the compiler links them only
  when a program calls one of their builtins. On Linux the backend links a
  static SQLite with the B-tree driver when `HPHP_SQLITE_LIB` is set, and the
  system library otherwise.
- New builtins: string builders (`sb_*`), typed integer arrays (`iarr_*`),
  request-scope compatibility (`scope_begin`/`scope_end`/`str_persist`),
  byte/word memory accessors (`u8_at`, `i64_at`, …), HTTP/JWT/JSON helpers,
  and the full `sqlite_*`/`bt_*`/`epoll_*`/`stream_*` transport set.
- `password_hash()` no longer writes one byte past a stack buffer while
  encoding its salt (found by the sanitizer suite; `password_verify()` accepts
  the hashes it produces as before).
- Programs that never use SQLite or `io_uring` no longer link `libsqlite3` or
  `liburing`. The two benchmark-only HTTP engines (`holy_maxout_start()`,
  `holy_challenge_start()`) are no longer builtins; their sources stay under
  `benchmarks/maxout/` with a build note.
- A file that ends inside `/* …` is now rejected with an "unterminated block
  comment" error instead of reading past the end of the source, and deeply
  nested expressions (thousands of `(`, `!`, `**` or `{`) are rejected with
  "nesting too deep" instead of overflowing the parser's stack.
- New: `bash tests/fuzz/run.sh` builds and runs libFuzzer targets for the
  compiler front end and the string/array/JSON builtins (see
  `tests/fuzz/README.md`).

## 1.0.2

Recorded after the fact; this is the last version before the changelog was
introduced.

- UI library 2.0: one theme, no coordinates, text measured in logical pixels,
  scrolling windows.
- Chromium (WebView2) can be hosted in a HolyPHP window.
- Threading and async libraries; imports without a file extension.
- Release pipeline fixes: stale installer payload, registry URL, version skew;
  winget manifests at spec 1.12.0.
