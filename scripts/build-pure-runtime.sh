#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
compiler="${HPHP:-$root/build/hphp-native-v3}"
out_dir="$root/build/runtime-pure"
mode="linux"

for arg in "$@"; do
    case "$arg" in
        --linux) mode="linux" ;;
        --win64) mode="win64" ;;
        --all)   mode="all" ;;
        *)
            echo "usage: bash scripts/build-pure-runtime.sh [--linux|--win64|--all]" >&2
            exit 2
            ;;
    esac
done

mkdir -p "$out_dir"

build_linux() {
    local out_obj="$out_dir/hphp_rt_pure.o"
    "$compiler" emit --freestanding --emit=obj "$root/src/runtime/hp_rt.hphp" -o "$out_obj"
    local undef
    undef="$(nm -u "$out_obj")"
    if [ -n "$undef" ]; then
        echo "build-pure-runtime: unexpected undefined symbols in $out_obj:" >&2
        echo "$undef" >&2
        exit 1
    fi
    local sz
    sz="$(wc -c < "$out_obj")"
    echo "build-pure-runtime: ok ($out_obj, ${sz} bytes, 0 undefined symbols)"
}

build_win64() {
    local out_obj="$out_dir/hphp_rt_pure_win64.obj"
    "$compiler" emit --freestanding --target=windows --emit=obj "$root/src/runtime/hp_rt.hphp" -o "$out_obj"
    if ! command -v x86_64-w64-mingw32-nm >/dev/null 2>&1; then
        echo "build-pure-runtime: missing x86_64-w64-mingw32-nm" >&2
        exit 1
    fi
    local allowed_re='^(ExitProcess|GetLastError|VirtualAlloc|VirtualFree|GetStdHandle|CreateFileA|ReadFile|WriteFile|CloseHandle|SetFilePointerEx|GetFileSizeEx|GetFileInformationByHandle|GetFileAttributesA|DeleteFileA|RemoveDirectoryA|MoveFileExA|CreateDirectoryA|GetCurrentDirectoryA|SetCurrentDirectoryA|GetFullPathNameA|GetModuleFileNameA|GetTempPathA|FindFirstFileA|FindNextFileA|FindClose|FlushFileBuffers|LockFileEx|UnlockFileEx|GetDiskFreeSpaceExA|GetCommandLineA|GetEnvironmentStringsA|FreeEnvironmentStringsA|GetCurrentProcessId|GetCurrentThreadId|GetCurrentProcess|GetProcessTimes|GetSystemTimeAsFileTime|QueryPerformanceCounter|QueryPerformanceFrequency|Sleep|SwitchToThread|GetSystemInfo|CreatePipe|SetHandleInformation|PeekNamedPipe|CreateProcessA|WaitForSingleObject|GetExitCodeProcess|TerminateProcess|CreateThread|TlsAlloc|TlsGetValue|TlsSetValue|WSAStartup|WSAGetLastError|socket|connect|bind|listen|accept|send|recv|sendto|recvfrom|closesocket|shutdown|setsockopt|ioctlsocket|getpeername|getsockname|WSAPoll|SystemFunction036)$'
    local bad=""
    while IFS= read -r line; do
        local sym
        sym="$(echo "$line" | awk '{print $NF}')"
        [ -z "$sym" ] && continue
        if ! echo "$sym" | grep -Eq "$allowed_re"; then
            bad="${bad}  ${sym}"$'\n'
        fi
    done < <(x86_64-w64-mingw32-nm -u "$out_obj")
    if [ -n "$bad" ]; then
        echo "build-pure-runtime: unexpected non-Win32 undefined symbols in $out_obj:" >&2
        printf "%s" "$bad" >&2
        exit 1
    fi
    local cnt sz
    cnt="$(x86_64-w64-mingw32-nm -u "$out_obj" | grep -c . || true)"
    sz="$(wc -c < "$out_obj")"
    echo "build-pure-runtime: ok ($out_obj, ${sz} bytes, ${cnt} Win32 DLL symbols, 0 libc/msvcrt)"
}

case "$mode" in
    linux) build_linux ;;
    win64) build_win64 ;;
    all)   build_linux; build_win64 ;;
esac
