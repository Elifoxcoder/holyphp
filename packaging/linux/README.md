# HolyPHP — Linux installers (.deb + AppImage)

Both packages ship the **self-hosted native x86-64 `hphp` single binary** with
the precompiled runtime archives (including vendored SQLite and io_uring) and
all standard libraries embedded via the `HPHPRT01` ELF trailer — imports work
completely offline, and **no GCC or C compiler is required** to compile or run
HolyPHP programs. Only `binutils` (`ld`) and `libc6-dev` (`crt*.o`, `libc`,
`libm`) are needed on the host.

Extra third-party packages can be installed via the built-in package manager:

```bash
hphp pkg install <name>
```

## Build (on Linux or WSL)

```bash
bash packaging/linux/make-deb.sh        # -> packaging/linux/out/holyphp_2.0.0_amd64.deb
bash packaging/linux/make-appimage.sh   # -> packaging/linux/out/HolyPHP-2.0.0-x86_64.AppImage
```

Both scripts build `./hphp` automatically if missing or outdated via
`packaging/linux/build-linux.sh` (which runs the 3-stage bit-for-bit verified
self-hosting bootstrap `scripts/build-selfhost.sh` and embeds the standalone
bundle). Building from source requires `gcc` (only for `build-runtime.sh`),
`binutils`, `libc6-dev`, `python3`, and `dpkg-deb`.

## The `.deb` — system install

```bash
sudo apt install ./holyphp_2.0.0_amd64.deb
```

| Installs | Role |
|---|---|
| `/usr/bin/hphp` | Standalone self-hosted compiler (runtime + stdlib embedded) |
| `/usr/lib/holyphp/common-install-wizard.sh` | Wizard steps run by `postinst` |
| `/usr/share/doc/holyphp/README` | Project readme |

`apt` pulls in `binutils` and `libc6-dev` automatically — no `gcc` or
`build-essential` needed. After unpacking, `postinst` verifies `/usr/bin/hphp`,
checks for `ld` and `crt1.o`, and prints quick-start hints. `prerm` reminds you
that packages installed via the manager live in `~/.local/share/hphp` and
survive removal.

## The AppImage — portable + optional install wizard

```bash
./HolyPHP-2.0.0-x86_64.AppImage run hello.hphp   # zero-install: runs from anywhere
./HolyPHP-2.0.0-x86_64.AppImage install          # wizard: adds to PATH, checks ld/libc6-dev
./HolyPHP-2.0.0-x86_64.AppImage uninstall        # undo the PATH entries
```

`install` (in `AppDir/AppRun`) prepends the AppImage's own directory to `PATH`
in `~/.profile` and `~/.bashrc` — idempotent, marker-guarded, no admin rights —
so plain `hphp ...` works in new shells. It also verifies the bundled binary and
checks for `ld` and `libc6-dev`. With AppImageLauncher installed, first
double-click offers menu integration too.

## Layout

```
packaging/linux/
  build-linux.sh                 self-hosted standalone ELF build
  make-deb.sh                    stages the tree + dpkg-deb --build
  make-appimage.sh               stages AppDir + appimagetool
  common-install-wizard.sh       shared wizard steps (verify/path/done)
  debian/DEBIAN/{control,postinst,prerm}
  AppDir/{AppRun,hphp.desktop}   AppImage entry points
  hphp.png                       optional 256x256 icon
  out/                           build artifacts
```
