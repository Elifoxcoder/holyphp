# HolyPHP Language Support for VS Code

Production-grade VS Code language tooling for **HolyPHP 2.1+**, powered by the **native compiler-backed `hphp lsp`** language server (with an automatic zero-dependency Node.js fallback for older `hphp` binaries).

## Features

- **Real Compiler Diagnostics** — live syntax, type-checker, and borrow-checker diagnostics as you type, automatically clearing stale errors when fixed.
- **Method & Symbol Documentation** — extracts `/** ... */`, `/* ... */`, `///`, and `//` doc-comments for classes, interfaces, traits, structs, enums, **methods**, **fields**, constants, and functions (`fn` and `function`) across open and imported files.
- **Rich Hover** — hover over `$obj->method()`, `$this->method()`, `Class::staticMethod()`, inherited methods, classes, fields, locals (with inferred types), keywords, and all 550+ HolyPHP builtins (signature, parameters, return type, unsafe warning, and examples).
- **Type-Aware Autocomplete** — `$obj->` / `$this->` member completion (walking inheritance), `Class::` static & enum completion, `import "..."` path completion, `new Class`, locals, functions, and builtins with clean snippet placeholders.
- **Signature Help** — live active-parameter highlighting for functions, methods (`$obj->foo(`), static calls (`Class::bar(`), `new Class(`, and builtins.
- **Navigation & Refactoring** — cross-file Go-to-Definition (including `import "..."` paths and inherited methods), hierarchical Document Symbols outline, Find References, Rename, Quick Fixes, Inlay Hints, and Document Formatting (`hphp fmt`).
- **`<?hphp` & `<?php` Syntax Highlighting** — full TextMate grammar including `<?hphp` tags, PHPDoc `@param`/`@return` tags, generics, and all compiler builtins.

## Commands

- `HolyPHP: Run Project or Current File` (`Ctrl+F5` or Editor Title Play button — runs project entrypoint if inside a HolyPHP project, otherwise active file)
- `HolyPHP: Run Current File` (always runs only the active `.hphp` file)
- `HolyPHP: Build native executable`
- `HolyPHP: Check current file` (`Ctrl+Shift+M`)
- `HolyPHP: Format current file`
- `HolyPHP: Show IR (hphp emit)`
- `HolyPHP: Show Assembly (hphp emit --asm)`
- `HolyPHP: Create new project`
- `HolyPHP: Install package`
- `HolyPHP: Run Doctor`
- `HolyPHP: Restart Language Server`
- `HolyPHP: Browse Built-in Reference`
- `HolyPHP: Enable HolyPHP Icon with Material Icon Theme`

## Settings

| Setting | Default | Description |
|---|---|---|
| `holyphp.compilerPath` | `""` | Explicit path to `hphp` binary (overrides `holyphp.hphpPath`, workspace `./hphp`, and `PATH`). |
| `holyphp.hphpPath` | `"hphp"` | Path to the `hphp` compiler binary. |
| `holyphp.lspMode` | `"auto"` | `"auto"` (native `hphp lsp` when supported, fallback otherwise), `"native"`, or `"fallback"`. |
| `holyphp.diagnostics` | `true` | Enable live compiler diagnostics. |
| `holyphp.diagnosticsMode` | `"type"` | Check on typing (`"type"`) or save (`"save"`) in fallback mode. |
| `holyphp.diagnosticsDebounce` | `300` | Debounce delay (ms) in fallback mode. |
| `holyphp.maxIndexedFiles` | `5000` | Maximum workspace `.hphp` files indexed for navigation. |
