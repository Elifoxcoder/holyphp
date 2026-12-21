# HolyPHP v2 — Twelve Dollar Server Challenge Submission

A direct-mode HTTP/1.1 keep-alive feed server written in **HolyPHP v2** (compiled natively to x86-64 ELF via the HolyPHP compiler, created with `hphp create`).

## Architecture Highlights

- **Direct-mode multi-ring `io_uring`**: Serves `HOST:PORT` directly (no Nginx) over 8 `SO_REUSEPORT` listeners with `TCP_NODELAY`, `SO_RCVBUF=16384`, `IORING_REGISTER_FILES2 | SPARSE` across 6 rings (~393k direct descriptors under `LimitNOFILE=65535`), `IOU_PBUF_RING_MMAP` provided buffers (with Ubuntu 6.8 `resv0=1` compatibility retry), and zero-copy receive (`HPHP_RECV_ZEROCOPY=1`).
- **Zero boxed PHP arrays/maps in the hot loop**: Connection tables (`socks`, `lasts`, `sockList`), poll event lists (`readyIds`, `writableIds`), feed scratch slabs (`fRows`, `fUids`, `fHits`, `fCounts`), and `HeldWrite` queues all live in flat unboxed `iarr` slabs accessed directly via `unsafe {}` raw pointers. Rare partial-recv / partial-send maps are guarded by O(1) counters (`nPartialBuf`, `nOut`) so they are never probed in the common path.
- **Phased pass execution**:
  - **Phase 1 (Reads)**: Accepts → writable flushes → in-place zero-copy HTTP parsing & routing. `GET /feed` walks the `posts` B-tree tail (guarded by startup parity verification against `posts_created_at_id_idx` plus per-row monotonic `created_at` checks, falling back to index/SQL if ever violated), counts likes in one `likes_post_id_idx` range scan, resolves authors in a batched sorted B-tree seek, decodes SQLite records inline, and AVX2/SSE2 JSON-escapes straight into a `sb` buffer with HTTP header headroom (`stream_send_sb`). `GET /posts/:id` uses the same B-tree read cursors with full payload-size bounds checks.
  - **Phase 2 (Durable Group Commit)**: Closes all B-tree cursors in strict LIFO order before mutating the database. Writes collected during the tunable write window (`HPHP_WRITE_GROUP_MS=8`, `HPHP_WRITE_BATCH_CAP=192`) are pre-validated on arrival (HS256 JWT with precomputed HMAC-SHA256 ipad/opad & required `exp` checked **before** `:id` validation; strict RFC 8259 JSON parser with JS `trim()` and 1–500 UTF-8 codepoint validation) and committed atomically in a single `BEGIN IMMEDIATE ... COMMIT` using prepared SQL (`INSERT INTO posts (user_id, body, created_at)` with server-formatted UTC `created_at` + `sqlite_last_insert_rowid()`, and `INSERT INTO likes ... SELECT ... WHERE EXISTS ... ON CONFLICT (user_id, post_id) DO NOTHING`). Responses are sent only after `COMMIT` succeeds.
  - **Phase 3 (Housekeeping & 2 GB Memory-Wall Immunity)**: Rate-limited idle keep-alive sweep (`90s >= 65s`) and a background `PASSIVE` WAL checkpointer (`unix-excl` + WAL commit write-coalescing + streaming `sync_file_range` / `posix_fadvise(DONTNEED)` strictly on `$SQLITE_PATH` and `-wal`).

## Challenge Rules Compliance

- Uses stock unmodified SQLite amalgamation (pinned & SHA-256 verified) with pure `sqlite3Btree*` read cursor APIs only (zero writes to private `BtCursor` fields, zero B-tree writes).
- Zero cross-request response caching, zero read coalescing across requests, zero JWT caching, and zero serving of uncommitted writes.
- `posix_fadvise(DONTNEED)` is restricted exclusively to `$SQLITE_PATH` and its `-wal` file.
- Optional on-box PGO in `build.sh` trains strictly on a freshly generated synthetic scratch database (deleting seeding `.gcda` files before training) with zero committed profiles.

## Credits & Acknowledgments

This v2 submission builds on HolyPHP v1 (`holyphp-io-uring-elifoxcoder`) and incorporates several systems-engineering patterns pioneered and documented by leading submissions in `twelve-dollar-server-challenge`, including:
- `ficshscript` and `nish` for documenting the Linux 6.8 `IOU_PBUF_RING_MMAP` compatibility retry (Launchpad #2162843), `SQLITE_CONFIG_PCACHE2` `xRekey` lock-byte page remap, THP page-cache sizing, streaming `sync_file_range` + `posix_fadvise(DONTNEED)` checkpoint eviction, startup-verified table-tail feed scan with monotonic `created_at` guard, server-bound `created_at` + `sqlite3_last_insert_rowid()`, and Rule-10 compliant on-box synthetic PGO training.

## Build & Run

```bash
sudo bash install.sh
bash build.sh
SQLITE_PATH=/path/to/feed.db JWT_SECRET=twelve-dollar-challenge HOST=0.0.0.0 PORT=80 ./start.sh
```

## Verified Local Benchmark Results (Real `ext4`, `MemoryMax=1967M`, `MemorySwapMax=0`, `LimitNOFILE=65535`)

- **Compliance**: `42/42` checks passed (`test/test.sh`) in both direct `io_uring` mode and classic `epoll` fallback.
- **Official 5-Minute Hold (`60s` ramp + `300s` hold + `30s` ramp-down, `CPUQuota=30%` Synteq 1-vCPU equiv, `~326k` VU RPS `30,649 req/s`)**:
  - **Errors**: `0 / 10,150,206` (`0.000%`)
  - **Latency**: `p50 = 1.25 ms`, `p95 = 7.55 ms`, `p99 = 9.75 ms`, `max = 48.42 ms`
  - **Memory & Storage**: `cgroup_peak = 679 MB`, `max_rss = 90 MB` (flat), `max_file_cache = 34 MB`, `max_wal = 96 MB`, `majflt = 0`
- **400k-VU equiv (`37,677 req/s`, `CPUQuota=30%`, 60s hold)**: `0.000%` errors, `p95 = 439.5 ms`, `p99 = 472.5 ms`, `max = 575.2 ms`, `max_rss = 96 MB`, `max_file_cache = 29 MB`.
- **250k Real Concurrent Keep-Alive Connections (`100%` CPU, 60s hold)**: `26,463 req/s`, `0.000%` errors, `p95 = 7.05 ms`, `p99 = 9.65 ms`, `max_rss = 97 MB`, `max_file_cache = 31 MB`.
