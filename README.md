# HolyPHP

**A compiled, memory-safe, PHP-inspired programming language with native executables and compile-time ownership checks.**

HolyPHP compiles `.hphp` source files directly to native executables. It keeps the approachable syntax of PHP—`$variables`, `echo`, `foreach`, associative arrays, string interpolation, classes, and familiar built-in functions—while adding compile-time borrow checking, explicit ownership (`own<T>`), optional static typing, and `unsafe` blocks for raw pointers and FFI.

```php
<?hphp
// hello.hphp — <?hphp, <?php, or tagless files all work; no main() required
$name = "world";
echo "Hello, {$name}!\n";

// types are optional — add them where you want guarantees
function fib(int $n): int {
    if ($n < 2) { return $n; }
    return fib($n - 1) + fib($n - 2);
}
echo "fib(10) = " . fib(10) . "\n";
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
- **Self-hosted native compiler & multi-target backends.**
  - **Linux x86-64 (`src/hphp/`):** Self-hosted compiler written in HolyPHP that compiles directly to standalone ELF64 x86-64 executables with **zero GCC / GNU `as` dependency** at user compile time. Distributed as a single binary with the runtime, core libraries, and offline docs embedded.
  - **Windows & freestanding C backend (`src/hphpc/`):** C compiler supporting native Windows builds (via MinGW/GCC) as well as `--freestanding` bare-metal C emission for OS and embedded development.
- **Built-ins & package ecosystem.**
  - **595** PHP-style built-in functions available globally without imports (strings, arrays, math, JSON, regex, files, time, sockets, SQLite, interactive terminal I/O) — [reference](https://hphp.ch/builtins.html).
  - **9 bundled core libraries** (`http`, `async`, `testing`, `cli`, `thread`, `dotenv`, `websocket`, `html`, `ide`) plus built-in SQLite runtime support, alongside **50+ additional official libraries** in [`packages/lib/`](packages/lib/) (`holyui` for native GTK 3 / Win32 desktop GUIs, `yaml`, `toml`, `csv`, `xml`, `jwt`, `markdown`, `router`, `cron`, `semver`, `uuid`, `validate`, `lru`, `trie`, `graph`, `cipher`, `totp`, `logger`, `template`, and more), installable via `hphp install` from the public HolyPHP registry (itself written in HolyPHP).
- **Complete developer toolchain.** Project scaffolding (`hphp create`), manifests and lockfiles (`hphp.yaml` / `hphp.lock`), test runner (`hphp test`), formatter (`hphp fmt`), offline documentation (`hphp doc`), environment diagnostics (`hphp doctor`), IR/assembly inspection (`hphp emit`), and a native Language Server (`hphp lsp`).
- **VS Code extension (`packages/extension/hphp/`, v0.5.1).** Backed by `hphp lsp` with syntax highlighting, completions, hover documentation, live diagnostics, Play button and project runner, and a file icon theme.

---

## Install

| Platform | How | External compiler required? |
|---|---|---|
| **Linux x86-64** | Standalone binary, `.deb` (`sudo apt install ./holyphp_<version>_amd64.deb`), or AppImage from [Releases](https://github.com/Elifoxcoder/holyphp/releases/latest) | **No** — self-hosted ELF64 backend (zero GCC; needs `binutils`/libc dev files, plus GTK 3 and a graphical session for `holyui` desktop apps) |
| **Windows** | `winget install hphp`, or the installer from [Releases](https://github.com/Elifoxcoder/holyphp/releases/latest) (no admin rights required) | **Yes** — MinGW with GCC, e.g., via MSYS2 (the installer checks and guides setup) |

---

## CLI & Project Workflow

### Single-file commands

```bash
hphp app.hphp                     # compile and run (shorthand)
hphp run app.hphp                 # compile and run
hphp dev app.hphp                 # fast dev run (-O0)
hphp build app.hphp -o app        # build a standalone native executable
hphp check app.hphp               # type- & borrow-check only
hphp emit app.hphp --emit=ir      # inspect SSA IR
hphp emit app.hphp --emit=asm     # inspect generated x86-64 assembly
```

### Projects & packages

```bash
hphp create myapp                 # scaffold a new project with hphp.yaml and tests/
hphp run                          # run the project entry (also: build, check)
hphp test                         # run tests/*.hphp (optional filter & flags)
hphp install                      # install dependencies from hphp.yaml (keeps hphp.lock)
hphp install jwt                  # add a dependency (--dev for require-dev)
hphp update                       # update dependencies within allowed versions
hphp remove jwt                   # remove a dependency
hphp deps                         # list installed dependencies
hphp pkg help                     # package registry commands (init, publish, etc.)
```

### Developer tools & common flags

```bash
hphp fmt [file|dir]               # format code (--check, --write)
hphp doc <name>                   # offline docs for a builtin (--search <query>)
hphp doctor                       # inspect toolchain, embedded bundle, linker & cache
hphp lsp                          # start the native Language Server (stdio)
hphp help [command|topic]         # manual (topics: flags, env, tags)
```

Common flags: `-O0` | `-O1` | `-O2`, `--release`, `--debug`, `--strict`, `--watch`, `--no-cache`, `--verbose`, `--time`, `--diag=rich|compact|quiet|json`.

---

## Language Tour

### Ownership, borrows, and `unsafe`

```php
function bump(int &$r): void {
    $r += 1;
}

$n = 41;
bump($n);                         // $n is now 42

unsafe {                          // raw pointers and FFI are restricted to unsafe
    $p = &$n;
    echo "deref: " . (*$p) . "\n";
}
```

### Classes, typed arrays, and closures

```php
class Counter {
    public int $value = 0;

    public function add(int $delta): void {
        $this->value += $delta;
    }
}

$c = new Counter();
$steps: [int] = [1, 2, 3, 4];
$apply = function(int $x) use ($c): void { $c->add($x); };

foreach ($steps as $s) {
    $apply($s);
}
echo $c->value . "\n";            // 10
```

### Concurrency (`thread` and `async`)

```php
import "thread";

$ch = chan_new();
$t = thread_spawn(function() use ($ch): void {
    chan_send($ch, "done");
});
echo chan_recv($ch) . "\n";
thread_join($t);
```

### Desktop GUI (`holyui`)

Install `holyui` with `hphp install holyui`, then:

```php
import "holyui";

$root = new VBox(10);
$root->setPadding(20);
$root->add(new Label("Welcome to HolyUI"));
$stage = new Stage();
$stage->setScene(new Scene($root, 420, 180));
$stage->show();
ui_run_main();
```

More examples are in [`examples/`](examples/). The full language reference is at **[hphp.ch/lang.html](https://hphp.ch/lang.html)**.

---

## Building from Source & Testing

### Self-hosted Linux x86-64 compiler (`src/hphp/`)

```bash
bash scripts/build-runtime.sh     # build runtime static archives
bash scripts/build-selfhost.sh    # bootstrap stage 1 -> stage 2 -> stage 3 & bundle
```

### C backend / Windows / freestanding (`src/hphpc/`)

```bash
bash scripts/build.sh             # build ./hphp(.exe) with embedded runtime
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

HolyPHP maintains two compiler pipelines sharing the same language specification and runtime library:

- **Self-hosted native x86-64 pipeline (`src/hphp/`):**
  `lexer` → `parser` → `sema` → `borrow checker` → `SSA IR` → `optimizer` → `x86-64 MIR` → `register allocator` → `ELF64 encoder` → `linker`
- **C / Windows / freestanding pipeline (`src/hphpc/`):**
  `lexer` → `parser` → `sema` → `borrow checker` → `C codegen` (including `--freestanding` bare-metal C mode) → `gcc` / MinGW

The runtime (`src/hphpc/runtime/`) provides values, strings, copy-on-write and typed arrays, hash maps, sorting, exceptions, cycle-collecting reference counting, threads/channels, sockets, `io_uring`, SQLite, and desktop GUI bindings.

| Path | Contents |
|---|---|
| `src/hphp/` | Self-hosted compiler (core, frontend, SSA IR/optimizer, x86-64 backend, CLI/LSP/formatter/package driver) |
| `src/hphpc/` | C compiler backend (including Windows and `--freestanding` modes) |
| `src/hphpc/runtime/` | Embedded runtime library (`hphp_rt`, `hphp_std`, `hphp_sort`, `hphp_thr`, `hphp_uring`, `hphp_sqlite`, `hphp_ui`, `hphp_wv2`) |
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
