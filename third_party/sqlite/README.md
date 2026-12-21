# SQLite 3.54.1 (vendored)

HolyPHP ships one fixed, stock unmodified SQLite amalgamation so that the
`sqlite_*` and `bt_*` builtins behave identically everywhere from a clean
checkout, with no system package and no network access. The B-tree cursor
builtins in `src/hp_btree.c` use strictly SQLite's read-only `sqlite3Btree*`
cursor APIs inside transactions (zero modifications to `sqlite3.c`, zero
writes to private `BtCursor` fields, zero B-tree writes).

## Provenance

| | |
|---|---|
| Version | 3.54.1 (encoded `3540100`, `SQLITE_VERSION_NUMBER 3054001`) |
| Source ID | `2026-10-16 14:45:20 555e07ef33f69a0957d24d8e555b702464a131d6f1607f4c3c1e4551e8e6ca76` |
| Archive | `sqlite-amalgamation-3540100.zip` |
| Downloaded from | `https://sqlite.org/2026/sqlite-amalgamation-3540100.zip` |
| Files kept | `sqlite3.c`, `sqlite3.h`, `sqlite3ext.h` |
| License | Public domain (`sqlite3.h` header, https://www.sqlite.org/copyright.html) |

Checksums:

```
sqlite-amalgamation-3540100.zip  SHA-256  0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9
sqlite3.c                        SHA-256  0c657666d819f261cc4007526ad57e1669de9949df7a8ea847aa284a2bf0ee52
sqlite3.c                        SHA3-256 e2b869d3003b33c942b7dd7063604fbc53553e1b66609570df39b9b7b558ee81
sqlite3.h                        SHA-256  d6c84557261893439b341d2e6c35187ae3ea24fbfd843ad94616f72d89242b8c
sqlite3ext.h                     SHA-256  48963abfefb41ac329ef9d706acb5eadba952a99a748285c9ded6b5e0942721b
```

`.gitattributes` keeps these files byte-for-byte (`-text`), so the hashes above
hold after a checkout on any platform.

## How it is built

`scripts/build-runtime.sh` builds unmodified `third_party/sqlite/sqlite3.c`
together with `src/hp_btree.c` and `src/hphpc/runtime/hphp_sqlite.c` into
`build/runtime-lib/libhphp_sqlite.a`, supporting `-march=x86-64-v3`, LTO,
symbol internalization, and optional on-box PGO (`HPHP_PGO_GEN` / `HPHP_PGO_USE`).
`-fno-strict-aliasing` is required for SQLite amalgamation builds.
