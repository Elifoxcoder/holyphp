#!/usr/bin/env python3
"""embed-bundle.py — Deterministically attach/verify/strip an HPHPRT01 standalone
runtime + stdlib trailer on a Linux ELF64 `hphp` compiler binary.

Trailer layout (appended immediately after the bare ELF64 image):
  Payload (at payload_offset, length payload_len):
    <count:u32_le>
    Repeated `count` times (sorted deterministically by (kind, name)):
      <kind:u8>          1 = runtime archive (runtime-lib/<name>)
                         2 = stdlib source   (lib/<name>)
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
import os
import stat
import struct
import sys
from pathlib import Path

MAGIC = b"HPHPRT01"
FOOTER_SIZE = 32
KIND_RT = 1
KIND_LIB = 2
REQUIRED_RT_ARCHIVES = (
    "libhphp_rt_mt.a",
    "libhphp_rt_st.a",
    "libhphp_sqlite.a",
    "libhphp_std.a",
    "libhphp_uring.a",
)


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


def validate_payload(payload: bytes) -> tuple[int, int]:
    """Verify payload framing and return (rt_count, lib_count)."""
    plen = len(payload)
    if plen < 4:
        raise ValueError("payload truncated (<4 bytes)")
    (count,) = struct.unpack_from("<I", payload, 0)
    pos = 4
    rt_count = 0
    lib_count = 0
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
        else:
            raise ValueError(f"entry {idx} has invalid kind {kind}")
    if pos != plen:
        raise ValueError(f"trailing unparsed payload bytes: {plen - pos}")
    return rt_count, lib_count


def build_payload(rt_dir: Path, lib_dir: Path) -> tuple[bytes, int, int]:
    entries: list[tuple[int, str, bytes]] = []

    # 1. Runtime static archives (strictly all 5 required, sorted by name)
    for name in sorted(REQUIRED_RT_ARCHIVES):
        p = rt_dir / name
        if not p.is_file():
            raise FileNotFoundError(f"missing runtime archive: {p}")
        entries.append((KIND_RT, name, p.read_bytes()))
    rt_count = len(entries)

    # 2. Standard library .hphp files (sorted deterministically by POSIX path)
    if not lib_dir.is_dir():
        raise FileNotFoundError(f"missing stdlib directory: {lib_dir}")
    lib_paths = sorted(
        (p for p in lib_dir.rglob("*.hphp") if p.is_file()),
        key=lambda p: p.relative_to(lib_dir).as_posix(),
    )
    if not lib_paths:
        raise FileNotFoundError(f"no .hphp files found under {lib_dir}")
    for p in lib_paths:
        rel = p.relative_to(lib_dir).as_posix()
        entries.append((KIND_LIB, rel, p.read_bytes()))
    lib_count = len(lib_paths)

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

    return bytes(buf), rt_count, lib_count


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
    ap.add_argument("--lib-dir", type=Path, default=repo_root / "packages" / "lib", help="Standard library directory")
    ap.add_argument("--check", action="store_true", help="Verify HPHPRT01 trailer and exit 0/1")
    ap.add_argument("--strip", action="store_true", help="Strip HPHPRT01 trailer only")
    args = ap.parse_args()

    src = args.binary
    if not src.is_file():
        print(f"embed-bundle: binary not found: {src}", file=sys.stderr)
        return 1

    raw = src.read_bytes()
    if len(raw) < 64 or raw[:4] != b"\x7fELF":
        print(f"embed-bundle: not an ELF binary: {src}", file=sys.stderr)
        return 1

    if args.check:
        info = parse_footer(raw)
        if info is None:
            print(f"embed-bundle: FAIL {src}: no valid HPHPRT01 trailer", file=sys.stderr)
            return 1
        off, plen, h64 = info
        try:
            rt_c, lib_c = validate_payload(raw[off : off + plen])
        except ValueError as e:
            print(f"embed-bundle: FAIL {src}: invalid payload: {e}", file=sys.stderr)
            return 1
        print(
            f"embed-bundle: OK {src} (bare={off}B, payload={plen}B, "
            f"rt={rt_c}, lib={lib_c}, hash64={h64:016x})"
        )
        return 0

    src_mode = stat.S_IMODE(src.stat().st_mode) | 0o755
    dst = args.out if args.out is not None else src
    bare, stripped = strip_trailer(raw)

    if args.strip:
        write_atomic(dst, bare, src_mode)
        print(f"embed-bundle: stripped {stripped} trailer(s) -> {dst} ({len(bare)} bytes)")
        return 0

    payload, rt_c, lib_c = build_payload(args.rt_dir, args.lib_dir)
    payload_offset = len(bare)
    payload_len = len(payload)
    hash64 = fnv1a_64(payload)
    footer = struct.pack("<8sQQQ", MAGIC, payload_offset, payload_len, hash64)
    out_bytes = bare + payload + footer

    write_atomic(dst, out_bytes, src_mode)
    sha = hashlib.sha256(out_bytes).hexdigest()
    print(
        f"embed-bundle: {dst} "
        f"(bare={payload_offset}B, payload={payload_len}B, total={len(out_bytes)}B, "
        f"rt={rt_c}, lib={lib_c}, hash64={hash64:016x}, sha256={sha})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
