#!/usr/bin/env python3
"""embed-bundle.py — Deterministically attach/verify/strip an HPHPRT01 standalone
runtime + lean core stdlib + builtin docs trailer on a Linux ELF64 `hphp` binary.

Trailer layout (appended immediately after the bare ELF64 image):
  Payload (at payload_offset, length payload_len):
    <count:u32_le>
    Repeated `count` times (sorted deterministically by (kind, name)):
      <kind:u8>          1 = runtime archive (runtime-lib/<name>)
                         2 = stdlib source   (lib/<name>)
                         3 = bundled docs    (docs/<name>)
      <name_len:u16_le>
      <data_len:u32_le>
      <name_bytes>       UTF-8 POSIX relative path
      <data_bytes>       raw file bytes

  Footer (32 bytes at EOF):
    "HPHPRT01"           8 bytes magic
    <payload_offset:u64_le>
    <payload_len:u64_le>
    <hash64:u64_le>      FNV-1a-64 of the payload bytes
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
from pathlib import Path

MAGIC = b"HPHPRT01"
FOOTER_SIZE = 32
KIND_RT = 1
KIND_LIB = 2
KIND_DOC = 3

REQUIRED_RT_ARCHIVES = (
    "libhphp_rt_mt.a",
    "libhphp_rt_st.a",
    "libhphp_sqlite.a",
    "libhphp_std.a",
    "libhphp_uring.a",
)

# Lean core standard libraries bundled into standalone binaries by default.
# Transitive imports of any library in CORE_LIBS are discovered automatically.
# Note: `sqlite` is provided directly by the runtime (`libhphp_sqlite.a`) and
# also included if a `packages/lib/sqlite/` wrapper exists.
CORE_LIBS = (
    "testing",
    "cli",
    "http",
    "dotenv",
    "sqlite",
    "async",
    "thread",
    "websocket",
    "html",
)

_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)
_LINE_COMMENT_RE = re.compile(r"//[^\n]*|#[^\n]*")
_IMPORT_RE = re.compile(r"""\bimport\s+["']([^"']+)["']""")


def fnv1a_64(data: bytes) -> int:
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def parse_footer(data: bytes):
    """Return (payload_offset, payload_len, hash64) if a valid HPHPRT01 footer is
    present at EOF, otherwise None."""
    n = len(data)
    if n < 64 + FOOTER_SIZE:
        return None
    foot_off = n - FOOTER_SIZE
    if data[foot_off : foot_off + 8] != MAGIC:
        return None
    payload_offset, payload_len, hash64 = struct.unpack(
        "<QQQ", data[foot_off + 8 : n]
    )
    if payload_offset < 64 or payload_len < 4:
        return None
    if payload_offset + payload_len != foot_off:
        return None
    actual_hash = fnv1a_64(data[payload_offset : payload_offset + payload_len])
    if actual_hash != hash64:
        return None
    return (payload_offset, payload_len, hash64)


def strip_trailer(data: bytes) -> tuple[bytes, int]:
    """Idempotently strip any valid HPHPRT01 trailers from the end of `data`."""
    stripped = 0
    while True:
        info = parse_footer(data)
        if info is None:
            break
        payload_offset, _, _ = info
        data = data[:payload_offset]
        stripped += 1
    return data, stripped


def validate_payload(payload: bytes) -> tuple[int, int, int]:
    """Verify payload framing and return (rt_count, lib_count, doc_count)."""
    plen = len(payload)
    if plen < 4:
        raise ValueError("payload truncated (<4 bytes)")
    (count,) = struct.unpack_from("<I", payload, 0)
    pos = 4
    rt_count = 0
    lib_count = 0
    doc_count = 0
    for idx in range(count):
        if pos + 7 > plen:
            raise ValueError(f"entry {idx} header truncated at {pos}")
        kind, name_len, data_len = struct.unpack_from("<BHI", payload, pos)
        pos += 7
        if pos + name_len + data_len > plen:
            raise ValueError(f"entry {idx} body truncated at {pos}")
        name = payload[pos : pos + name_len].decode("utf-8")
        if not name or name.startswith("/") or ".." in name.split("/"):
            raise ValueError(f"entry {idx} has unsafe path: {name!r}")
        pos += name_len + data_len
        if kind == KIND_RT:
            rt_count += 1
        elif kind == KIND_LIB:
            lib_count += 1
        elif kind == KIND_DOC:
            doc_count += 1
        else:
            raise ValueError(f"entry {idx} has invalid kind {kind}")
    if pos != plen:
        raise ValueError(f"trailing unparsed payload bytes: {plen - pos}")
    return rt_count, lib_count, doc_count


def _extract_lib_imports(src: str) -> list[str]:
    """Return top-level library stems referenced by non-relative `import` statements."""
    cleaned = _BLOCK_COMMENT_RE.sub(" ", src)
    cleaned = _LINE_COMMENT_RE.sub("", cleaned)
    stems: list[str] = []
    for m in _IMPORT_RE.finditer(cleaned):
        spec = m.group(1).strip()
        if not spec or spec.startswith(".") or spec.startswith("/"):
            continue
        stem = spec.split("/", 1)[0]
        if stem.endswith(".hphp"):
            stem = stem[:-5]
        if stem:
            stems.append(stem)
    return stems


def collect_lib_paths(lib_dir: Path, all_libs: bool) -> list[Path]:
    """Collect .hphp files from `lib_dir`: either all libraries (`all_libs=True`)
    or the lean CORE_LIBS closure including all transitive imports."""
    if not lib_dir.is_dir():
        raise FileNotFoundError(f"missing stdlib directory: {lib_dir}")

    if all_libs:
        paths = sorted(
            (p for p in lib_dir.rglob("*.hphp") if p.is_file()),
            key=lambda p: p.relative_to(lib_dir).as_posix(),
        )
        if not paths:
            raise FileNotFoundError(f"no .hphp files found under {lib_dir}")
        return paths

    selected_dirs: set[str] = set()
    queue: list[str] = []
    for name in CORE_LIBS:
        if (lib_dir / name).is_dir():
            selected_dirs.add(name)
            queue.append(name)

    while queue:
        cur = queue.pop(0)
        cur_dir = lib_dir / cur
        for p in sorted(cur_dir.rglob("*.hphp")):
            if not p.is_file():
                continue
            text = p.read_text(encoding="utf-8", errors="replace")
            for dep in _extract_lib_imports(text):
                if dep in selected_dirs:
                    continue
                if (lib_dir / dep).is_dir():
                    selected_dirs.add(dep)
                    queue.append(dep)
                else:
                    raise ValueError(
                        f"core library {cur!r} ({p.relative_to(lib_dir).as_posix()}) "
                        f"has dangling import {dep!r}"
                    )

    paths: list[Path] = []
    for dname in sorted(selected_dirs):
        for p in (lib_dir / dname).rglob("*.hphp"):
            if p.is_file():
                paths.append(p)
    paths.sort(key=lambda p: p.relative_to(lib_dir).as_posix())
    if not paths:
        raise FileNotFoundError(f"no core library .hphp files found under {lib_dir}")
    return paths


def _tsv_escape(s: str) -> str:
    return (
        s.replace("\\", "\\\\")
        .replace("\t", "\\t")
        .replace("\r", "")
        .replace("\n", "\\n")
    )


def _format_params(params_list) -> str:
    if not isinstance(params_list, list) or not params_list:
        return ""
    lines: list[str] = []
    for item in params_list:
        if not isinstance(item, dict):
            continue
        pname = str(item.get("n", "")).strip()
        ptype = str(item.get("t", "")).strip()
        pdesc = str(item.get("d", "")).strip()
        opt = item.get("req", True) is False
        head = f"${pname}" if pname else "arg"
        if ptype:
            head += f" ({ptype})"
        if opt:
            head += " [optional]"
        if pdesc:
            lines.append(f"{head} — {pdesc}")
        else:
            lines.append(head)
    return "\n".join(lines)


def build_builtins_tsv(scripts_dir: Path) -> bytes | None:
    """Generate a compact deterministic `builtins.tsv` from
    `scripts/builtin-docs.js` and `scripts/builtin-examples.js`."""
    docs_js = scripts_dir / "builtin-docs.js"
    ex_js = scripts_dir / "builtin-examples.js"
    if not docs_js.is_file():
        return None

    docs_map: dict[str, str] = {}
    ex_map: dict[str, dict] = {}

    node = shutil.which("node")
    if node:
        js_code = (
            "const path = require('path');"
            "const docs = require(path.resolve(process.argv[1]));"
            "let ex = {};"
            "try { ex = require(path.resolve(process.argv[2])); } catch (_) {}"
            "process.stdout.write(JSON.stringify({docs, ex}));"
        )
        proc = subprocess.run(
            [node, "-e", js_code, str(docs_js), str(ex_js)],
            capture_output=True,
            text=True,
            check=True,
        )
        parsed = json.loads(proc.stdout)
        docs_map = parsed.get("docs") or {}
        ex_map = parsed.get("ex") or {}
    else:
        # Pure-Python fallback for `name: "desc",` entries in builtin-docs.js.
        text = docs_js.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r'^\s*([A-Za-z_][A-Za-z0-9_]*)\s*:\s*"((?:\\.|[^"\\])*)"', text, re.M):
            name = m.group(1)
            desc = bytes(m.group(2), "utf-8").decode("unicode_escape")
            docs_map[name] = desc

    all_names = sorted(set(docs_map.keys()) | set(ex_map.keys()))
    lines: list[str] = []
    for name in all_names:
        desc = str(docs_map.get(name, "")).strip()
        ex_entry = ex_map.get(name) if isinstance(ex_map.get(name), dict) else {}
        params = _format_params(ex_entry.get("params"))
        ret = str(ex_entry.get("ret", "")).strip()
        ex_src = str(ex_entry.get("ex", "")).strip()
        see_raw = ex_entry.get("see")
        see = ", ".join(str(x) for x in see_raw) if isinstance(see_raw, list) else ""
        row = "\t".join(
            [
                _tsv_escape(name),
                _tsv_escape(desc),
                _tsv_escape(params),
                _tsv_escape(ret),
                _tsv_escape(ex_src),
                _tsv_escape(see),
            ]
        )
        lines.append(row)

    return ("\n".join(lines) + "\n").encode("utf-8")


def build_payload(
    rt_dir: Path,
    lib_dir: Path,
    scripts_dir: Path,
    all_libs: bool = False,
    include_docs: bool = True,
    pure_rt_obj: Path | None = None,
    pure_only: bool = False,
) -> tuple[bytes, int, int, int]:
    entries: list[tuple[int, str, bytes]] = []

    # 1. Runtime objects: bundle hphp_rt_pure.o when available + legacy C archives unless pure_only
    has_pure = pure_rt_obj is not None and pure_rt_obj.is_file()
    if has_pure:
        entries.append((KIND_RT, "hphp_rt_pure.o", pure_rt_obj.read_bytes()))
    if not pure_only:
        all_c_present = all((rt_dir / name).is_file() for name in REQUIRED_RT_ARCHIVES)
        if all_c_present:
            for name in sorted(REQUIRED_RT_ARCHIVES):
                p = rt_dir / name
                entries.append((KIND_RT, name, p.read_bytes()))
        elif not has_pure:
            for name in sorted(REQUIRED_RT_ARCHIVES):
                p = rt_dir / name
                if not p.is_file():
                    raise FileNotFoundError(f"missing runtime archive: {p}")
    elif not has_pure:
        raise FileNotFoundError(f"missing pure runtime object: {pure_rt_obj}")
    rt_count = len(entries)

    # 2. Standard library .hphp files (lean CORE_LIBS closure by default, or --all-libs)
    lib_paths = collect_lib_paths(lib_dir, all_libs=all_libs)
    for p in lib_paths:
        rel = p.relative_to(lib_dir).as_posix()
        entries.append((KIND_LIB, rel, p.read_bytes()))
    lib_count = len(lib_paths)

    # 3. Compact builtin documentation index (docs/builtins.tsv)
    doc_count = 0
    if include_docs:
        tsv = build_builtins_tsv(scripts_dir)
        if tsv is not None:
            entries.append((KIND_DOC, "builtins.tsv", tsv))
            doc_count = 1

    entries.sort(key=lambda e: (e[0], e[1]))

    buf = bytearray()
    buf += struct.pack("<I", len(entries))
    for kind, name, content in entries:
        name_b = name.encode("utf-8")
        if len(name_b) > 0xFFFF:
            raise ValueError(f"entry name too long: {name}")
        if len(content) > 0xFFFFFFFF:
            raise ValueError(f"entry too large: {name}")
        buf += struct.pack("<BHI", kind, len(name_b), len(content))
        buf += name_b
        buf += content

    return bytes(buf), rt_count, lib_count, doc_count


def write_atomic(dst: Path, data: bytes, mode: int) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.parent / f".{dst.name}.embed.{os.getpid()}.tmp"
    try:
        with open(tmp, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.chmod(tmp, mode)
        os.replace(tmp, dst)
    except Exception:
        if tmp.exists():
            try:
                tmp.unlink()
            except OSError:
                pass
        raise


def main() -> int:
    repo_root = Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser(
        description="Attach, verify, or strip the HPHPRT01 standalone bundle on an hphp ELF binary."
    )
    ap.add_argument("binary", type=Path, help="Input ELF64 hphp binary")
    ap.add_argument("--out", type=Path, default=None, help="Output path (default: update binary in place)")
    ap.add_argument("--rt-dir", type=Path, default=repo_root / "build" / "runtime-lib", help="Runtime archives directory")
    ap.add_argument("--pure-rt-obj", type=Path, default=repo_root / "build" / "runtime-pure" / "hphp_rt_pure.o", help="Pure-HolyPHP zero-libc runtime object")
    ap.add_argument("--pure-only", action="store_true", help="Bundle only hphp_rt_pure.o without legacy C11 archives")
    ap.add_argument("--lib-dir", type=Path, default=repo_root / "packages" / "lib", help="Standard library directory")
    ap.add_argument("--scripts-dir", type=Path, default=repo_root / "scripts", help="Scripts directory containing builtin-docs.js")
    ap.add_argument("--all-libs", action="store_true", help="Bundle all libraries under --lib-dir instead of lean CORE_LIBS")
    ap.add_argument("--no-docs", action="store_true", help="Do not embed docs/builtins.tsv")
    ap.add_argument("--check", action="store_true", help="Verify HPHPRT01 trailer and exit 0/1")
    ap.add_argument("--strip", action="store_true", help="Strip HPHPRT01 trailer only")
    args = ap.parse_args()

    src = args.binary
    if not src.is_file():
        print(f"embed-bundle: binary not found: {src}", file=sys.stderr)
        return 1

    raw = src.read_bytes()
    if len(raw) < 64 or (raw[:4] != b"\x7fELF" and raw[:2] != b"MZ"):
        print(f"embed-bundle: not an ELF or PE executable: {src}", file=sys.stderr)
        return 1

    if args.check:
        info = parse_footer(raw)
        if info is None:
            print(f"embed-bundle: FAIL {src}: no valid HPHPRT01 trailer", file=sys.stderr)
            return 1
        off, plen, h64 = info
        try:
            rt_c, lib_c, doc_c = validate_payload(raw[off : off + plen])
        except ValueError as e:
            print(f"embed-bundle: FAIL {src}: invalid payload: {e}", file=sys.stderr)
            return 1
        print(
            f"embed-bundle: OK {src} (bare={off}B, payload={plen}B, "
            f"rt={rt_c}, lib={lib_c}, doc={doc_c}, hash64={h64:016x})"
        )
        return 0

    src_mode = stat.S_IMODE(src.stat().st_mode) | 0o755
    dst = args.out if args.out is not None else src
    bare, stripped = strip_trailer(raw)

    if args.strip:
        write_atomic(dst, bare, src_mode)
        print(f"embed-bundle: stripped {stripped} trailer(s) -> {dst} ({len(bare)} bytes)")
        return 0

    payload, rt_c, lib_c, doc_c = build_payload(
        args.rt_dir,
        args.lib_dir,
        args.scripts_dir,
        all_libs=args.all_libs,
        include_docs=not args.no_docs,
        pure_rt_obj=args.pure_rt_obj,
        pure_only=args.pure_only,
    )
    payload_offset = len(bare)
    payload_len = len(payload)
    hash64 = fnv1a_64(payload)
    footer = struct.pack("<8sQQQ", MAGIC, payload_offset, payload_len, hash64)
    out_bytes = bare + payload + footer

    write_atomic(dst, out_bytes, src_mode)
    sha = hashlib.sha256(out_bytes).hexdigest()
    mode_tag = "all-libs" if args.all_libs else "core-libs"
    print(
        f"embed-bundle: {dst} "
        f"(bare={payload_offset}B, payload={payload_len}B, total={len(out_bytes)}B, "
        f"rt={rt_c}, lib={lib_c} [{mode_tag}], doc={doc_c}, hash64={hash64:016x}, sha256={sha})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
