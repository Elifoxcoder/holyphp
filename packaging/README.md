# HolyPHP installers

Self-contained install wizards for **HolyPHP 3.0.2**. Every package carries the
single `hphp` binary with its built-in ELF64 / PE32+ linker, pure-HolyPHP
zero-C11 runtime, and bundled core libraries (`async`, `cli`, `dotenv`, `html`,
`http`, `ide`, `mail`, `testing`, `thread`, `websocket`) already embedded —
`import "async";` works offline, with zero external compiler or linker required.
Additional libraries come from the public registry (the compiled-in default):

```bash
hphp pkg search
hphp pkg install <name>
```

| Target | Builder | Result | PATH strategy |
|---|---|---|---|
| Windows (MSIX) | `packaging/windows/make-msix.ps1` | `HolyPHP-3.0.2-x64.msix` | App execution alias in `%LOCALAPPDATA%\Microsoft\WindowsApps` (already on PATH); wizard fallback for the no-MSIX route |
| Windows (setup.exe) | `packaging/windows/make-exe.ps1` | `HolyPHP-3.0.2-x64-setup.exe` | Standard Inno Setup wizard (choose folder, PATH checkbox, Apps & features uninstaller); per-user, no admin |
| Windows (wizard only) | `Install-HolyPHP.ps1` | install to `%LOCALAPPDATA%\HolyPHP` | Appends to the user PATH (`HKCU\Environment`), no admin |
| Debian/Ubuntu | `packaging/linux/make-deb.sh` | `holyphp_3.0.2_amd64.deb` | `/usr/bin/hphp` — on PATH for all users |
| Linux (AppImage) | `packaging/linux/make-appimage.sh` | `HolyPHP-3.0.2-x86_64.AppImage` | Zero-install, or `AppImage install` prepends itself to `~/.profile` / `~/.bashrc` |

No GCC, MinGW, `binutils`, or `libc6-dev` is required on either platform.

## Build one

```powershell
# Windows — uses build\hphp-standalone.exe (bash scripts/build-selfhost-win64.sh)
powershell -File packaging/windows/make-msix.ps1
powershell -File packaging/windows/make-exe.ps1   # bootstraps Inno Setup per-user if missing
```

```bash
# Linux/WSL — builds ./hphp itself if missing
bash packaging/linux/make-deb.sh
bash packaging/linux/make-appimage.sh
```

Artifacts land in `packaging/*/out/`. See `windows/README.md` and
`linux/README.md` for signing, install, and uninstall details.
