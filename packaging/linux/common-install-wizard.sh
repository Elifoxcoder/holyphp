#!/bin/sh
# common-install-wizard.sh — shared installer logic for the Linux packages.
#
# Two ways to use it:
#   * sourced (functions become available), or
#   * executed with a subcommand, which is what debian/postinst does:
#       common-install-wizard.sh banner            print the header
#       common-install-wizard.sh verify <bin>      check the binary runs
#       common-install-wizard.sh path <dir>        add <dir> to PATH (user)
#       common-install-wizard.sh linker            check for ld and libc6-dev
#       common-install-wizard.sh libs              package-manager hints
#       common-install-wizard.sh done              closing hint
#
# The standalone compiler carries the runtime archives and standard libraries.
# No GCC is required; only binutils (ld) and libc6-dev are needed to link.

hphp_banner() {
    echo ""
    echo "  HolyPHP installer"
    echo "  -----------------"
}

# verify <hphp-binary> — run it once and show its help line
hphp_verify() {
    if "$1" --help >/dev/null 2>&1; then
        echo "  [ok]   compiler runs: $1"
        return 0
    fi
    echo "  [FAIL] $1 did not run (missing loader? run 'ldd \"$1\"')"
    return 1
}

# add_to_path <dir> — ensure <dir> is on PATH for login + interactive shells,
# without admin rights. Writes ~/.profile and ~/.bashrc markers (idempotent).
hphp_add_to_path() {
    _dir="$1"
    _marker="# added by HolyPHP installer"
    _changed=0

    for _rc in "$HOME/.profile" "$HOME/.bashrc"; do
        [ -f "$_rc" ] || touch "$_rc"
        if ! grep -qs "$_marker" "$_rc"; then
            {
                echo ""
                echo "$_marker"
                echo "case \":\$PATH:\" in *\":$_dir:\"*) ;; *) PATH=\"$_dir:\$PATH\" ;; esac"
            } >> "$_rc"
            _changed=1
        fi
    done

    if [ "$_changed" = 1 ]; then
        echo "  [ok]   $_dir prepended to PATH in ~/.profile and ~/.bashrc"
        echo "         (open a new shell, or: source ~/.profile)"
    else
        echo "  [ok]   PATH already set up"
    fi
}

# check_linker — hphp shells out to ld to link compiled object files; no GCC needed
hphp_check_linker() {
    if command -v ld >/dev/null 2>&1; then
        echo "  [ok]   linker found: $(command -v ld) (no GCC required)"
    else
        echo "  [warn] ld not found — 'hphp run/build' needs the system ELF linker."
        echo "         install it with:  sudo apt install binutils libc6-dev"
    fi
    if [ -f /usr/lib/x86_64-linux-gnu/crt1.o ] || [ -f /usr/lib64/crt1.o ] || [ -f /usr/lib/crt1.o ]; then
        echo "  [ok]   libc startup objects found (libc6-dev)"
    else
        echo "  [warn] libc6-dev not found — install with:  sudo apt install libc6-dev"
    fi
}

# libs_hint — explain the libraries embedded in this compiler build
hphp_libs_hint() {
    echo "  [info] bundled libraries: async, cli, html, http, ide, json, testing, thread, ui, and websocket."
}

hphp_done_hint() {
    echo ""
    echo "  Done. Try:  hphp run hello.hphp"
    echo ""
}

# ---- CLI dispatch (used by debian/postinst) --------------------------------
if [ "$#" -gt 0 ] && [ -n "$1" ]; then
    case "$1" in
        banner) hphp_banner ;;
        verify) hphp_verify "${2:?usage: $0 verify <binary>}" ;;
        path)   hphp_add_to_path "${2:?usage: $0 path <dir>}" ;;
        linker|gcc) hphp_check_linker ;;
        libs)   hphp_libs_hint ;;
        done)   hphp_done_hint ;;
        *) echo "common-install-wizard.sh: unknown step '$1'" >&2; exit 1 ;;
    esac
fi
