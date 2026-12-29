# HolyPHP

**A compiled, memory-safe, PHP-inspired programming language with native executables and compile-time ownership checks.**

HolyPHP compiles `.hphp` source files directly to native executables. It keeps the approachable syntax of PHP—`$variables`, `echo`, `foreach`, associative arrays, string interpolation, classes, and familiar built-in functions—while adding compile-time borrow checking, explicit ownership (`own<T>`), optional static typing, and `unsafe` blocks for raw pointers and FFI.

```php
<?hphp
echo "Hello World";
```

```bash
hphp run hello.hphp
```

Website, language guide, built-in reference, and online playground: **[hphp.ch](https://hphp.ch)** · Downloads: **[GitHub Releases](https://github.com/Elifoxcoder/holyphp/releases/latest)**

---

## Highlights

- **Familiar PHP-style syntax.** `$variables`, `echo`, `foreach`, associative arrays, string interpolation, classes, inheritance, interfaces, traits, closures, exceptions (`try`/`catch`/`finally`), and optional `<?hphp` / `<?php` opening tags.
- **Compile-time memory safety.** A borrow checker enforces multiple shared borrows xor one mutable borrow and rejects use-after-move. Ownership is explicit with `own<T>`, managed values use reference counting with cycle collection and weak references, scoped memory regions are supported, and raw pointers / FFI live strictly inside `unsafe { }`.
- **Gradual static typing.** Type inference handles quick scripts (`$x = 5`), while explicit annotations (`int`, `float`, `string`, `bool`, typed arrays `[T]`, nullable types, typed function and method signatures) catch errors early and enable tighter native codegen.
- **Self-hosted native x86-64 compiler.** Written in HolyPHP (`src/hphp/`), it compiles `.hphp` source directly to standalone native ELF64 (Linux) or PE32+ (Windows) x86-64 executables with **built-in linkers and pure-HolyPHP runtimes** — zero C11, zero GCC, zero `as`, zero external `ld`, zero `libc` on Linux, and zero MinGW/`msvcrt` on Windows (imports strictly `KERNEL32.dll`, `ADVAPI32.dll`, `WS2_32.dll`). Distributed as a single binary with the runtime, core libraries, and offline docs embedded. *(An optional `--freestanding` bare-metal mode is also supported.)*
- **Built-ins & package ecosystem.**
  - **595** PHP-style built-in functions available globally without imports (strings, arrays, math, JSON, regex, files, time, sockets, SQLite, interactive terminal I/O) — [reference](https://hphp.ch/builtins.html).
  - **9 bundled core libraries** (`http`, `async`, `testing`, `cli`, `thread`, `dotenv`, `websocket`, `html`, `ide`) plus built-in SQLite runtime support, alongside **50+ additional official libraries** in [`packages/lib/`](packages/lib/) installable via `hphp install` from the public HolyPHP registry (itself written in HolyPHP).
- **Complete developer toolchain.** Project scaffolding (`hphp create`), manifests and lockfiles (`hphp.yaml` / `hphp.lock`), test runner (`hphp test`), formatter (`hphp fmt`), offline documentation (`hphp doc`), environment diagnostics (`hphp doctor`), IR/assembly inspection (`hphp emit`), and a native Language Server (`hphp lsp`).
- **VS Code extension (`packages/extension/hphp/`, v0.5.1).** Backed by `hphp lsp` with syntax highlighting, completions, hover documentation, live diagnostics, Play button and project runner, and a file icon theme.

---

## Install

| Platform | How | External compiler required? |
|---|---|---|
| **Linux x86-64** | Standalone `hphp-linux-x86_64` or `.deb` (`sudo apt install ./holyphp_3.0.2_amd64.deb`) from [Releases](https://github.com/Elifoxcoder/holyphp/releases/latest) | **No** — built-in ELF64 linker & pure-HolyPHP zero-`libc` runtime (zero GCC, zero `binutils`, zero `libc6-dev`) |
| **Windows x64** | Standalone `hphp-windows-x86_64.exe` from [Releases](https://github.com/Elifoxcoder/holyphp/releases/latest) (no admin rights required) | **No** — built-in PE32+ linker & pure-HolyPHP zero-`msvcrt` runtime (zero MinGW, zero GCC, zero external linker) |

---

## CLI & Project Workflow

```bash
hphp run app.hphp        # compile and run
hphp build app.hphp      # build a standalone executable
hphp check app.hphp      # type- & borrow-check only

hphp create myapp        # scaffold a new project
hphp install <pkg>       # add a dependency (hphp.yaml / hphp.lock)
hphp test                # run tests/*.hphp

hphp fmt                 # format source files
hphp doc <name>          # offline built-in reference
hphp lsp                 # start the native Language Server
```

Run `hphp help` or see [hphp.ch/cli.html](https://hphp.ch/cli.html) for all commands and flags (`-O0|-O1|-O2`, `--release`, `--debug`, `--strict`, `--watch`, `--diag=rich|compact|quiet|json`).

---

## Language Tour

### Typed functions & borrows

```php
function increment(int &$n): void {
    $n += 1;
}

$x = 41;
increment($x);
echo $x; // 42
```

### Classes

```php
class Counter {
    public int $value = 0;

    public function add(int $n): void {
        $this->value += $n;
    }
}

$c = new Counter();
$c->add(5);
echo $c->value; // 5
```

### Exceptions

```php
try {
    throw new Exception("something went wrong");
} catch (Exception $e) {
    echo $e->getMessage();
}
```

More examples are in [`examples/`](examples/). The full language reference is at **[hphp.ch/lang.html](https://hphp.ch/lang.html)**.

---

## Building from Source & Testing

### Self-hosted native compiler (`src/hphp/` + `src/runtime/`)

```bash
bash scripts/build-pure-runtime.sh --all   # emit pure-HolyPHP Linux & Win64 runtimes
bash scripts/build-selfhost.sh             # Linux 3-stage bootstrap (zero GCC/as/ld)
bash scripts/build-selfhost-win64.sh       # Win64 2-stage bootstrap under Wine (zero MinGW/ld)
```

### Test suites

```bash
bash tests/run.sh                           # language & compiler test suite
bash scripts/test-selfhost.sh               # self-hosting compiler tests
python3 scripts/test-interactive.py         # interactive PTY / terminal I/O tests
node scripts/check-examples.js              # verify documented examples
cd packages/extension/hphp && npm test      # VS Code extension tests
```

---

## Architecture & Repository Layout

The self-hosted HolyPHP compiler (`src/hphp/`) compiles directly to native x86-64 machine code:

`lexer` → `parser` → `sema` → `borrow checker` → `SSA IR` → `optimizer` → `x86-64 MIR` → `register allocator` → `ELF64 / COFF encoder` → `built-in ELF64 / PE32+ linker`

The pure-HolyPHP runtime (`src/runtime/`) provides values, strings, copy-on-write and typed arrays, hash maps, sorting, exceptions, cycle-collecting reference counting, threads/channels, sockets, `io_uring`, SQLite, and direct Linux syscall / Win32 API bindings — with **zero C11** and zero `libc`/`msvcrt`.

| Path | Contents |
|---|---|
| `src/hphp/` | Self-hosted native compiler (core, frontend, SSA IR/optimizer, x86-64 backend, built-in `elf_link.hphp` & `pe_link.hphp` linkers, CLI/LSP/formatter/package driver) |
| `src/runtime/` | Pure-HolyPHP zero-C11 runtime (`hp_rt.hphp`, `linux_x86_64.hphp`, `win64_x86_64.hphp`, `sqlite_bt.hphp`, etc.) |
| `packages/lib/` | Official libraries (9 core bundled + 50+ registry packages) |
| `packages/extension/hphp/` | VS Code extension (`holyphp` v0.5.1) backed by `hphp lsp` |
| `docs/` | Website, tutorial, guides, and documentation ([hphp.ch](https://hphp.ch)) |
| `examples/` | Example programs and demos |
| `tests/` | Positive, negative, fuzz, project CLI, and manual test suites |
| `scripts/` | Build, bootstrap, bundling, doc generation, testing, and release scripts |
| `packaging/` | Linux (`.deb`, AppImage), Windows installer, and winget manifests |
| `registry/` | Package registry server written in HolyPHP |
| `tools/` | Companion apps and tooling (`playground-api`, `holyide`, `holybrowser`, `webview2`) |
| `benchmarks/` | Benchmarks and reference comparisons |

---

## Performance

HolyPHP compiles ahead of time to native machine code with static type specialization, SSA optimizations, and a tuned runtime (including fast sorting, open-addressing hash maps, and `io_uring` support on Linux).

In the public [Twelve Dollar Server Challenge](https://github.com/arjaythedev/twelve-dollar-server-challenge) (one HTTP API on a 1 vCPU / 2 GB VPS, scored by concurrent users held for five minutes), the HolyPHP submission holds **260,000 users**.¹

See [`benchmarks/`](benchmarks/) for local benchmarks and comparisons.

---

¹ Official benchmark of PR [#447](https://github.com/arjaythedev/twelve-dollar-server-challenge/pull/447): 260,000 users held for 5 minutes, p95 154 ms, p99 659 ms, 0 errors. See the [leaderboard](https://github.com/arjaythedev/twelve-dollar-server-challenge/blob/main/LEADERBOARD.md) and the [submission](https://github.com/arjaythedev/twelve-dollar-server-challenge/tree/main/submissions/holyphp-io-uring-elifoxcoder). An earlier head-to-head comparison against a Rust server on the same VPS is in [`benchmarks/maxout-vs-rust.md`](benchmarks/maxout-vs-rust.md).

## License

[MIT](LICENSE) © 2026 Elias Fuchs
