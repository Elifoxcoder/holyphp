/* ---- HolyPHP generic B-tree cursor binding ----
 * Compiled alongside stock unmodified SQLite 3.54.1 (zero edits to sqlite3.c).
 * Uses strictly SQLite's read-only sqlite3Btree* cursor APIs inside a read
 * transaction:
 *   - ZERO reads or writes of private BtCursor / MemPage / Btree fields
 *   - ZERO getAndInitPage / findCell / releasePage / sqlite3PagerRef calls
 *   - ZERO B-tree writes (all mutations go through prepared SQL statements)
 *   - ZERO cross-request row data caching (fresh sqlite3BtreePayloadFetch on
 *     every read; per-slot hints record only cursor positioning within the
 *     active read transaction and are invalidated on close or any DB change)
 */

#define HP_BT_POOL_N    32
#define HP_BT_POOL_MASK 31
#define HP_BT_MULTI_MAX 64
#define HP_BT_STACK_MAX (1 + HP_BT_POOL_N + HP_BT_POOL_N + HP_BT_MULTI_MAX + 1)

typedef struct HpBt {
    sqlite3 *db;
    Btree *pBt;
    KeyInfo *pKey;
    Pgno root;
    int isIndex;
    int isOpen;
    int curStride;                      /* 64-byte aligned sqlite3BtreeCursorSize() */
    int activeSlot;                     /* -1 = cur, 0..31 = poolCur[activeSlot] */
    int lastTotalChanges;               /* sqlite3_total_changes() guard */
    int curHintParsed;                  /* 1 iff cur has parsed local payload info */
    signed char rangeDir;               /* ping-pong edge for count_range: 0, -1, +1 */
    unsigned char *curBuf;              /* single primary cursor (CUR_POSTS_TAIL / range) */
    unsigned char *poolMem;             /* lazy 32-slot /posts/:id pool memory */
    unsigned char *feedMem;             /* lazy 32-slot dedicated /feed pool memory */
    unsigned char *multiMem;            /* lazy 64-slot multi-seek cursor memory */
    unsigned char *sweepBuf;            /* lazy dedicated sorted-sweep cursor */
    unsigned char poolOpen[HP_BT_POOL_N];
    unsigned char feedOpen[HP_BT_POOL_N];
    unsigned char multiOpen[HP_BT_MULTI_MAX];
    unsigned char sweepOpen;
    signed char sweepDir;               /* ping-pong edge for likes sorted sweep */
    int sweepParsed;                    /* 1 iff sweepBuf has parsed local payload info */
    sqlite3_int64 sweepKey;             /* last key positioned on sweepBuf */
    sqlite3_int64 slotHintKey[HP_BT_POOL_N];    /* nonzero = parked local parsed rowid */
    sqlite3_int64 feedHintKey[HP_BT_POOL_N];    /* dedicated /feed parked local rowid */
    signed char slotDir[HP_BT_POOL_N];          /* ping-pong edge for index pool slots */
    sqlite3_int64 multiHintKey[HP_BT_MULTI_MAX];/* nonzero = parked local parsed rowid */
    short openStack[HP_BT_STACK_MAX];           /* LIFO close stack for O(1) unlink */
    int openCount;
} HpBt;

typedef struct HpBtMulti {
    int n;
    const unsigned char *ptr[HP_BT_MULTI_MAX];
    int len[HP_BT_MULTI_MAX];
    unsigned char found[HP_BT_MULTI_MAX];
    sqlite3_int64 key[HP_BT_MULTI_MAX];
} HpBtMulti;

/* Thread-local freelist of zeroed HpBtMulti structs (avoids glibc bin churn;
 * only the struct storage is reused and every result is freshly populated). */
#define HP_BT_MULTI_POOL 64
static _Thread_local HpBtMulti *hp_bt_multi_pool[HP_BT_MULTI_POOL];
static _Thread_local int hp_bt_multi_pool_n;

static HpBtMulti *hp_bt_multi_alloc(void) {
    if (hp_bt_multi_pool_n > 0) return hp_bt_multi_pool[--hp_bt_multi_pool_n];
    return (HpBtMulti *)sqlite3_malloc(sizeof(HpBtMulti));
}
static void hp_bt_multi_free(HpBtMulti *m) {
    if (!m) return;
    if (hp_bt_multi_pool_n < HP_BT_MULTI_POOL) {
        hp_bt_multi_pool[hp_bt_multi_pool_n++] = m;
        return;
    }
    sqlite3_free(m);
}

static inline BtCursor *hp_bt_primary(HpBt *h) {
    return (BtCursor *)h->curBuf;
}
static inline BtCursor *hp_bt_pool_ptr(HpBt *h, int slot) {
    return (BtCursor *)(h->poolMem + (size_t)slot * (size_t)h->curStride);
}
static inline BtCursor *hp_bt_feed_ptr(HpBt *h, int slot) {
    return (BtCursor *)(h->feedMem + (size_t)slot * (size_t)h->curStride);
}
static inline BtCursor *hp_bt_multi_ptr(HpBt *h, int idx) {
    return (BtCursor *)(h->multiMem + (size_t)idx * (size_t)h->curStride);
}
static inline BtCursor *hp_bt_sweep_ptr(HpBt *h) {
    return (BtCursor *)h->sweepBuf;
}
static inline BtCursor *hp_bt_active_cur(HpBt *h) {
    if (h->activeSlot >= 0 && h->activeSlot < HP_BT_POOL_N && h->poolOpen[h->activeSlot]) {
        return hp_bt_pool_ptr(h, h->activeSlot);
    }
    return hp_bt_primary(h);
}

static void hp_bt_invalidate_hints(HpBt *h) {
    memset(h->slotHintKey, 0, sizeof(h->slotHintKey));
    memset(h->feedHintKey, 0, sizeof(h->feedHintKey));
    memset(h->slotDir, 0, sizeof(h->slotDir));
    memset(h->multiHintKey, 0, sizeof(h->multiHintKey));
    h->rangeDir = 0;
    h->curHintParsed = 0;
    h->sweepKey = 0;
    h->sweepParsed = 0;
    h->sweepDir = 0;
}

static inline void hp_bt_check_changes(HpBt *h) {
    int tc = sqlite3_total_changes(h->db);
    if (__builtin_expect(tc != h->lastTotalChanges, 0)) {
        hp_bt_invalidate_hints(h);
        h->lastTotalChanges = tc;
    }
}

static BtCursor *hp_bt_get_pool_cur(HpBt *h, int slot) {
    if (slot < 0 || slot >= HP_BT_POOL_N) return 0;
    if (h->poolOpen[slot]) return hp_bt_pool_ptr(h, slot);
    if (!h->poolMem) {
        h->poolMem = (unsigned char *)sqlite3_malloc64((sqlite3_uint64)HP_BT_POOL_N * (sqlite3_uint64)h->curStride);
        if (!h->poolMem) return 0;
    }
    BtCursor *c = hp_bt_pool_ptr(h, slot);
    sqlite3BtreeCursorZero(c);
    if (sqlite3BtreeCursor(h->pBt, h->root, 0, h->pKey, c) != SQLITE_OK) return 0;
    h->poolOpen[slot] = 1;
    h->slotHintKey[slot] = 0;
    h->slotDir[slot] = 0;
    if (h->openCount < HP_BT_STACK_MAX) {
        h->openStack[h->openCount++] = (short)(1 + slot);
    }
    return c;
}

static BtCursor *hp_bt_get_feed_cur(HpBt *h, int slot) {
    if (slot < 0 || slot >= HP_BT_POOL_N) return 0;
    if (h->feedOpen[slot]) return hp_bt_feed_ptr(h, slot);
    if (!h->feedMem) {
        h->feedMem = (unsigned char *)sqlite3_malloc64((sqlite3_uint64)HP_BT_POOL_N * (sqlite3_uint64)h->curStride);
        if (!h->feedMem) return 0;
    }
    BtCursor *c = hp_bt_feed_ptr(h, slot);
    sqlite3BtreeCursorZero(c);
    if (sqlite3BtreeCursor(h->pBt, h->root, 0, h->pKey, c) != SQLITE_OK) return 0;
    h->feedOpen[slot] = 1;
    h->feedHintKey[slot] = 0;
    if (h->openCount < HP_BT_STACK_MAX) {
        h->openStack[h->openCount++] = (short)(1 + HP_BT_POOL_N + slot);
    }
    return c;
}

static BtCursor *hp_bt_get_multi_cur(HpBt *h, int idx) {
    if (idx < 0 || idx >= HP_BT_MULTI_MAX) return 0;
    if (h->multiOpen[idx]) return hp_bt_multi_ptr(h, idx);
    if (!h->multiMem) {
        h->multiMem = (unsigned char *)sqlite3_malloc64((sqlite3_uint64)HP_BT_MULTI_MAX * (sqlite3_uint64)h->curStride);
        if (!h->multiMem) return 0;
    }
    BtCursor *c = hp_bt_multi_ptr(h, idx);
    sqlite3BtreeCursorZero(c);
    if (sqlite3BtreeCursor(h->pBt, h->root, 0, h->pKey, c) != SQLITE_OK) return 0;
    h->multiOpen[idx] = 1;
    h->multiHintKey[idx] = 0;
    if (h->openCount < HP_BT_STACK_MAX) {
        h->openStack[h->openCount++] = (short)(1 + 2 * HP_BT_POOL_N + idx);
    }
    return c;
}

static BtCursor *hp_bt_get_sweep_cur(HpBt *h) {
    if (h->sweepOpen) return hp_bt_sweep_ptr(h);
    if (!h->sweepBuf) {
        h->sweepBuf = (unsigned char *)sqlite3_malloc(h->curStride);
        if (!h->sweepBuf) return 0;
    }
    BtCursor *c = hp_bt_sweep_ptr(h);
    sqlite3BtreeCursorZero(c);
    if (sqlite3BtreeCursor(h->pBt, h->root, 0, h->pKey, c) != SQLITE_OK) return 0;
    h->sweepOpen = 1;
    h->sweepKey = 0;
    h->sweepParsed = 0;
    h->sweepDir = 0;
    if (h->openCount < HP_BT_STACK_MAX) {
        h->openStack[h->openCount++] = (short)(1 + 2 * HP_BT_POOL_N + HP_BT_MULTI_MAX);
    }
    return c;
}

/* Shared read-transaction tracker per Btree connection. */
typedef struct HpBtTxn {
    Btree *pBt;
    int depth;
    int owned;
    int used;
} HpBtTxn;

#define HP_BT_TXN_MAX 8
static HpBtTxn hp_bt_txns[HP_BT_TXN_MAX];

static HpBtTxn *hp_bt_txn_find(Btree *pBt) {
    for (int i = 0; i < HP_BT_TXN_MAX; i++)
        if (hp_bt_txns[i].used && hp_bt_txns[i].pBt == pBt) return &hp_bt_txns[i];
    return 0;
}

static HpBtTxn *hp_bt_txn_get(Btree *pBt) {
    HpBtTxn *t = hp_bt_txn_find(pBt);
    if (t) return t;
    for (int i = 0; i < HP_BT_TXN_MAX; i++) {
        if (!hp_bt_txns[i].used) {
            memset(&hp_bt_txns[i], 0, sizeof hp_bt_txns[i]);
            hp_bt_txns[i].used = 1;
            hp_bt_txns[i].pBt = pBt;
            return &hp_bt_txns[i];
        }
    }
    return 0;
}

static void hp_bt_txn_drop_if_empty(HpBtTxn *t) {
    if (!t || t->depth != 0) return;
    if (t->owned && t->pBt && sqlite3BtreeTxnState(t->pBt) == SQLITE_TXN_READ) {
        int rc = sqlite3BtreeCommit(t->pBt);
        if (rc != SQLITE_OK && sqlite3BtreeTxnState(t->pBt) == SQLITE_TXN_READ)
            sqlite3BtreeRollback(t->pBt, SQLITE_OK, 0);
    }
    memset(t, 0, sizeof *t);
}

static Index *hp_find_index(sqlite3 *db, const char *zName) {
    HashElem *k;
    for (k = sqliteHashFirst(&db->aDb[0].pSchema->idxHash); k; k = sqliteHashNext(k)) {
        Index *pIdx = (Index *)sqliteHashData(k);
        if (sqlite3StrICmp(pIdx->zName, zName) == 0) return pIdx;
    }
    return 0;
}

unsigned int hp_bt_root_impl(sqlite3 *db, const char *zName, int isIndex) {
    char *zErr = 0;
    if (!db || !zName) return 0;
    if (sqlite3Init(db, &zErr) != SQLITE_OK) { sqlite3_free(zErr); return 0; }
    if (isIndex) {
        Index *pIdx = hp_find_index(db, zName);
        return pIdx ? pIdx->tnum : 0;
    } else {
        Table *pTab = sqlite3FindTable(db, zName, "main");
        return pTab ? pTab->tnum : 0;
    }
}

/* Thread-local handle slab pool: recycles pre-allocated HpBt + curBuf +
 * poolMem + multiMem byte storage across bt_open/bt_close (ZERO open cursors
 * and ZERO row data retained when closed — eliminates ~20 KiB/handle
 * sqlite3_malloc/free churn on every write batch!). */
#define HP_BT_HANDLE_POOL 8
static _Thread_local HpBt *hp_bt_handle_pool[HP_BT_HANDLE_POOL];
static _Thread_local int hp_bt_handle_pool_n;

static HpBt *hp_bt_handle_alloc(int stride) {
    while (hp_bt_handle_pool_n > 0) {
        HpBt *h = hp_bt_handle_pool[--hp_bt_handle_pool_n];
        if (h->curStride == stride && h->curBuf) {
            return h;
        }
        if (h->poolMem) sqlite3_free(h->poolMem);
        if (h->feedMem) sqlite3_free(h->feedMem);
        if (h->multiMem) sqlite3_free(h->multiMem);
        if (h->sweepBuf) sqlite3_free(h->sweepBuf);
        if (h->curBuf) sqlite3_free(h->curBuf);
        sqlite3_free(h);
    }
    HpBt *h = (HpBt *)sqlite3_malloc(sizeof *h);
    if (!h) return 0;
    memset(h, 0, sizeof *h);
    h->curBuf = (unsigned char *)sqlite3_malloc(stride);
    if (!h->curBuf) { sqlite3_free(h); return 0; }
    h->curStride = stride;
    return h;
}

static void hp_bt_handle_recycle(HpBt *h) {
    if (!h) return;
    if (hp_bt_handle_pool_n < HP_BT_HANDLE_POOL) {
        h->db = 0;
        h->pBt = 0;
        h->pKey = 0;
        h->root = 0;
        h->isIndex = 0;
        h->isOpen = 0;
        h->activeSlot = -1;
        h->curHintParsed = 0;
        h->rangeDir = 0;
        h->openCount = 0;
        h->sweepOpen = 0;
        h->sweepDir = 0;
        h->sweepParsed = 0;
        h->sweepKey = 0;
        memset(h->poolOpen, 0, sizeof(h->poolOpen));
        memset(h->feedOpen, 0, sizeof(h->feedOpen));
        memset(h->multiOpen, 0, sizeof(h->multiOpen));
        memset(h->slotHintKey, 0, sizeof(h->slotHintKey));
        memset(h->feedHintKey, 0, sizeof(h->feedHintKey));
        memset(h->slotDir, 0, sizeof(h->slotDir));
        memset(h->multiHintKey, 0, sizeof(h->multiHintKey));
        hp_bt_handle_pool[hp_bt_handle_pool_n++] = h;
        return;
    }
    if (h->poolMem) sqlite3_free(h->poolMem);
    if (h->feedMem) sqlite3_free(h->feedMem);
    if (h->multiMem) sqlite3_free(h->multiMem);
    if (h->sweepBuf) sqlite3_free(h->sweepBuf);
    if (h->curBuf) sqlite3_free(h->curBuf);
    sqlite3_free(h);
}

void *hp_bt_open_impl(sqlite3 *db, const char *zName, int isIndex) {
    HpBt *h;
    Pgno root, lockRoot;
    KeyInfo *pKey = 0;
    HpBtTxn *txn = 0;
    Btree *pBt;
    int rc, stride;
    char *zErr = 0;
    if (!db || !zName) return 0;
    if (sqlite3Init(db, &zErr) != SQLITE_OK) { sqlite3_free(zErr); return 0; }
    pBt = sqlite3DbNameToBtree(db, "main");
    if (!pBt) return 0;
    if (isIndex) {
        Index *pIdx = hp_find_index(db, zName);
        Parse sParse;
        if (!pIdx) return 0;
        root = pIdx->tnum;
        lockRoot = pIdx->pTable->tnum;
        memset(&sParse, 0, sizeof sParse);
        sParse.db = db;
        pKey = sqlite3KeyInfoOfIndex(&sParse, pIdx);
        if (!pKey) return 0;
    } else {
        Table *pTab = sqlite3FindTable(db, zName, "main");
        if (!pTab) return 0;
        root = pTab->tnum;
        lockRoot = root;
    }
    stride = (sqlite3BtreeCursorSize() + 63) & ~63;
    h = hp_bt_handle_alloc(stride);
    if (!h) {
        if (pKey) sqlite3KeyInfoUnref(pKey);
        return 0;
    }
    h->db = db;
    h->pBt = pBt;
    h->pKey = pKey;
    h->root = root;
    h->isIndex = isIndex;
    h->activeSlot = -1;
    h->curHintParsed = 0;
    h->rangeDir = 0;
    h->openCount = 0;
    h->lastTotalChanges = sqlite3_total_changes(db);

    txn = hp_bt_txn_get(h->pBt);
    if (!txn) goto open_fail;
    if (txn->depth == 0) {
        txn->owned = (sqlite3BtreeTxnState(h->pBt) == SQLITE_TXN_NONE);
        if (txn->owned) {
            rc = sqlite3BtreeBeginTrans(h->pBt, 0, 0);
            if (rc != SQLITE_OK) goto open_fail;
        }
    }
#ifndef SQLITE_OMIT_SHARED_CACHE
    rc = sqlite3BtreeLockTable(h->pBt, lockRoot, 0);
    if (rc != SQLITE_OK) goto open_fail;
#else
    (void)lockRoot;
#endif
    sqlite3BtreeCursorZero(hp_bt_primary(h));
    rc = sqlite3BtreeCursor(h->pBt, root, 0, pKey, hp_bt_primary(h));
    if (rc != SQLITE_OK) goto open_fail;
    h->openStack[h->openCount++] = 0;
    txn->depth++;
    h->isOpen = 1;
    return h;

open_fail:
    if (txn && txn->depth == 0) hp_bt_txn_drop_if_empty(txn);
    if (pKey) sqlite3KeyInfoUnref(pKey);
    hp_bt_handle_recycle(h);
    return 0;
}

/* LIFO O(1)-per-cursor close: unlinks from the head of SQLite's cursor list. */
void hp_bt_close_impl(void *v) {
    HpBt *h = (HpBt *)v;
    HpBtTxn *txn;
    if (!h) return;
    if (h->isOpen) {
        while (h->openCount > 0) {
            int id = (int)h->openStack[--h->openCount];
            if (id == 0) {
                sqlite3BtreeCloseCursor(hp_bt_primary(h));
            } else if (id >= 1 && id <= HP_BT_POOL_N) {
                int s = id - 1;
                if (h->poolOpen[s]) {
                    sqlite3BtreeCloseCursor(hp_bt_pool_ptr(h, s));
                    h->poolOpen[s] = 0;
                }
            } else if (id > HP_BT_POOL_N && id <= 2 * HP_BT_POOL_N) {
                int s = id - 1 - HP_BT_POOL_N;
                if (h->feedOpen[s]) {
                    sqlite3BtreeCloseCursor(hp_bt_feed_ptr(h, s));
                    h->feedOpen[s] = 0;
                }
            } else if (id > 2 * HP_BT_POOL_N && id <= 2 * HP_BT_POOL_N + HP_BT_MULTI_MAX) {
                int m = id - 1 - 2 * HP_BT_POOL_N;
                if (h->multiOpen[m]) {
                    sqlite3BtreeCloseCursor(hp_bt_multi_ptr(h, m));
                    h->multiOpen[m] = 0;
                }
            } else if (id == 1 + 2 * HP_BT_POOL_N + HP_BT_MULTI_MAX) {
                if (h->sweepOpen) {
                    sqlite3BtreeCloseCursor(hp_bt_sweep_ptr(h));
                    h->sweepOpen = 0;
                }
            }
        }
        h->isOpen = 0;
        txn = hp_bt_txn_find(h->pBt);
        if (txn && txn->depth > 0) {
            txn->depth--;
            hp_bt_txn_drop_if_empty(txn);
        }
    }
    if (h->pKey) { sqlite3KeyInfoUnref(h->pKey); h->pKey = 0; }
    hp_bt_handle_recycle(h);
}

/* 1 = on a row, 0 = empty / past the end, -1 = error */
int hp_bt_first_impl(void *v) {
    HpBt *h = (HpBt *)v;
    int res = 1;
    if (!h || !h->isOpen) return -1;
    h->activeSlot = -1;
    h->rangeDir = 0;
    h->curHintParsed = 0;
    return sqlite3BtreeFirst(hp_bt_primary(h), &res) == SQLITE_OK ? (res ? 0 : 1) : -1;
}
int hp_bt_last_impl(void *v) {
    HpBt *h = (HpBt *)v;
    int res = 1;
    if (!h || !h->isOpen) return -1;
    h->activeSlot = -1;
    h->rangeDir = 0;
    h->curHintParsed = 0;
    return sqlite3BtreeLast(hp_bt_primary(h), &res) == SQLITE_OK ? (res ? 0 : 1) : -1;
}
int hp_bt_next_impl(void *v) {
    HpBt *h = (HpBt *)v;
    if (!h || !h->isOpen) return 0;
    if (h->activeSlot >= 0) h->slotHintKey[h->activeSlot] = 0;
    else { h->rangeDir = 0; h->curHintParsed = 0; }
    return sqlite3BtreeNext(hp_bt_active_cur(h), 0) == SQLITE_OK ? 1 : 0;
}
int hp_bt_prev_impl(void *v) {
    HpBt *h = (HpBt *)v;
    if (!h || !h->isOpen) return 0;
    if (h->activeSlot >= 0) h->slotHintKey[h->activeSlot] = 0;
    else { h->rangeDir = 0; h->curHintParsed = 0; }
    return sqlite3BtreePrevious(hp_bt_active_cur(h), 0) == SQLITE_OK ? 1 : 0;
}

/* Slot-pooled table seek with per-slot parsed-rowid cursor hint (0 = invalid).
 * Reuses cursor positioning within the active read transaction; no row bytes
 * are ever cached — payload is always read fresh via sqlite3BtreePayloadFetch. */
int hp_bt_seek_slot_impl(void *v, int slot, sqlite3_int64 rowid) {
    HpBt *h = (HpBt *)v;
    int res = 1;
    if (!h || !h->isOpen || h->isIndex) return -1;
    hp_bt_check_changes(h);
    slot &= HP_BT_POOL_MASK;
    BtCursor *c = hp_bt_get_pool_cur(h, slot);
    if (!c) return -1;
    h->activeSlot = slot;
    if (rowid != 0 && h->slotHintKey[slot] == rowid) {
        return 1;
    }
    h->slotHintKey[slot] = 0;
    if (sqlite3BtreeTableMoveto(c, (i64)rowid, 0, &res) != SQLITE_OK) return -1;
    if (res != 0) return 0;
    return 1;
}

int hp_bt_seek_impl(void *v, sqlite3_int64 rowid) {
    HpBt *h = (HpBt *)v;
    int res = 1;
    if (!h || !h->isOpen) return -1;
    if (!h->isIndex) {
        return hp_bt_seek_slot_impl(h, (int)(rowid & HP_BT_POOL_MASK), rowid);
    }
    h->activeSlot = -1;
    h->rangeDir = 0;
    h->curHintParsed = 0;
    return sqlite3BtreeTableMoveto(hp_bt_primary(h), (i64)rowid, 0, &res) == SQLITE_OK
        ? (res ? 0 : 1) : -1;
}

/* Combined slot-pooled seek + fresh PayloadFetch in a single runtime crossing.
 * Returns: 1 = found & fully local (*out_ptr, *out_len set),
 *          0 = not found,
 *         -1 = error or overflow record (caller falls back cleanly). */
int hp_bt_fetch_slot_impl(void *v, int slot, sqlite3_int64 rowid,
                          sqlite3_int64 *out_ptr, sqlite3_int64 *out_len) {
    HpBt *h = (HpBt *)v;
    u32 local = 0, total = 0;
    const void *p;
    int res = 1;
    if (!h || !h->isOpen || h->isIndex || !out_ptr || !out_len) return -1;
    *out_ptr = 0;
    *out_len = 0;
    hp_bt_check_changes(h);
    slot &= HP_BT_POOL_MASK;
    BtCursor *c = hp_bt_get_pool_cur(h, slot);
    if (!c) return -1;
    h->activeSlot = slot;
    if (rowid != 0 && h->slotHintKey[slot] == rowid) {
        p = sqlite3BtreePayloadFetch(c, &local);
        if (!p || local == 0) {
            h->slotHintKey[slot] = 0;
            return -1;
        }
        *out_ptr = (sqlite3_int64)(intptr_t)p;
        *out_len = (sqlite3_int64)local;
        return 1;
    }
    h->slotHintKey[slot] = 0;
    if (sqlite3BtreeTableMoveto(c, (i64)rowid, 0, &res) != SQLITE_OK) return -1;
    if (res != 0) return 0;
    total = sqlite3BtreePayloadSize(c);
    p = sqlite3BtreePayloadFetch(c, &local);
    if (!p || local != total || total == 0) return -1;
    if (rowid != 0) h->slotHintKey[slot] = rowid;
    *out_ptr = (sqlite3_int64)(intptr_t)p;
    *out_len = (sqlite3_int64)local;
    return 1;
}

/* Breakthrough #2: Sorted-sweep table fetch on a dedicated sweep cursor.
 * Designed for intra-pass sorted GET /posts/:id sweeps (Micro-Phase 1B):
 *   - Exact repeat (rowid == sweepKey): direct fresh PayloadFetch (~15 ns)
 *   - Short forward step (1 <= rowid - sweepKey <= 32): pure sqlite3BtreeNext()
 *     on the L1-hot leaf page (~35 ns vs ~300 ns root-to-leaf descent!)
 *   - Larger gap / backwards: sqlite3BtreeTableMoveto() fallback.
 * Returns: 1 = found & local (*out_ptr, *out_len set), 0 = missing, -1 = error/overflow. */
int hp_bt_fetch_sorted_impl(void *v, sqlite3_int64 rowid,
                            sqlite3_int64 *out_ptr, sqlite3_int64 *out_len) {
    HpBt *h = (HpBt *)v;
    u32 local = 0, total = 0;
    const void *p;
    if (!h || !h->isOpen || h->isIndex || !out_ptr || !out_len) return -1;
    *out_ptr = 0;
    *out_len = 0;
    hp_bt_check_changes(h);
    BtCursor *c = hp_bt_get_sweep_cur(h);
    if (!c) return -1;

    /* Case 1: exact repeat key -> direct fresh PayloadFetch */
    if (rowid != 0 && rowid == h->sweepKey && h->sweepParsed) {
        p = sqlite3BtreePayloadFetch(c, &local);
        if (__builtin_expect(p && local > 0, 1)) {
            *out_ptr = (sqlite3_int64)(intptr_t)p;
            *out_len = (sqlite3_int64)local;
            return 1;
        }
        h->sweepParsed = 0;
    }

    /* Case 2: short forward sweep (1 <= delta <= 32) via pure sqlite3BtreeNext() */
    if (h->sweepKey > 0 && rowid > h->sweepKey && (rowid - h->sweepKey) <= 32 && !sqlite3BtreeEof(c)) {
        for (int step = 0; step < 32; step++) {
            int rc = sqlite3BtreeNext(c, 0);
            if (rc == SQLITE_DONE) {
                h->sweepKey = 0;
                h->sweepParsed = 0;
                return 0;
            }
            if (rc != SQLITE_OK) {
                h->sweepKey = 0;
                h->sweepParsed = 0;
                return -1;
            }
            sqlite3_int64 ck = (sqlite3_int64)sqlite3BtreeIntegerKey(c);
            if (ck == rowid) {
                total = sqlite3BtreePayloadSize(c);
                p = sqlite3BtreePayloadFetch(c, &local);
                if (!p || local != total || total == 0) {
                    h->sweepKey = ck;
                    h->sweepParsed = 0;
                    return -1;
                }
                h->sweepKey = rowid;
                h->sweepParsed = 1;
                *out_ptr = (sqlite3_int64)(intptr_t)p;
                *out_len = (sqlite3_int64)local;
                return 1;
            }
            if (ck > rowid) {
                /* Proven absent: prev < rowid < ck */
                h->sweepKey = ck;
                h->sweepParsed = 0;
                return 0;
            }
        }
    }

    /* Case 3: TableMoveto fallback */
    h->sweepParsed = 0;
    int res = 1;
    if (sqlite3BtreeTableMoveto(c, (i64)rowid, 0, &res) != SQLITE_OK) {
        h->sweepKey = 0;
        return -1;
    }
    if (res != 0) {
        h->sweepKey = (!sqlite3BtreeEof(c)) ? (sqlite3_int64)sqlite3BtreeIntegerKey(c) : 0;
        return 0;
    }
    total = sqlite3BtreePayloadSize(c);
    p = sqlite3BtreePayloadFetch(c, &local);
    if (!p || local != total || total == 0) {
        h->sweepKey = rowid;
        return -1;
    }
    h->sweepKey = rowid;
    h->sweepParsed = 1;
    *out_ptr = (sqlite3_int64)(intptr_t)p;
    *out_len = (sqlite3_int64)local;
    return 1;
}

sqlite3_int64 hp_bt_rowid_impl(void *v) {
    HpBt *h = (HpBt *)v;
    if (!h || !h->isOpen) return -1;
    return (sqlite3_int64)sqlite3BtreeIntegerKey(hp_bt_active_cur(h));
}

const unsigned char *hp_bt_payload_impl(void *v, int *pn) {
    HpBt *h = (HpBt *)v;
    BtCursor *c;
    u32 amt = 0, total = 0;
    const void *p;
    if (!h || !h->isOpen || !pn) return 0;
    *pn = 0;
    c = hp_bt_active_cur(h);
    if (sqlite3BtreeEof(c)) return 0;
    if (h->activeSlot >= 0 && h->slotHintKey[h->activeSlot] != 0) {
        /* Already positioned & parsed in this read tx: fresh PayloadFetch only. */
        p = sqlite3BtreePayloadFetch(c, &amt);
        *pn = (int)amt;
        return (const unsigned char *)p;
    }
    total = sqlite3BtreePayloadSize(c);
    p = sqlite3BtreePayloadFetch(c, &amt);
    if (p && amt == total && total > 0 && h->activeSlot >= 0 && !h->isIndex) {
        sqlite3_int64 rk = (sqlite3_int64)sqlite3BtreeIntegerKey(c);
        if (rk != 0) h->slotHintKey[h->activeSlot] = rk;
    } else if (p && h->activeSlot < 0) {
        h->curHintParsed = 1;
    }
    *pn = (int)amt;
    return (const unsigned char *)p;
}

int hp_bt_payload_size_impl(void *v) {
    HpBt *h = (HpBt *)v;
    BtCursor *c;
    u32 amt = 0;
    if (!h || !h->isOpen) return 0;
    c = hp_bt_active_cur(h);
    if (sqlite3BtreeEof(c)) return 0;
    if (!(h->activeSlot >= 0 && h->slotHintKey[h->activeSlot] != 0) &&
        !(h->activeSlot < 0 && h->curHintParsed)) {
        (void)sqlite3BtreePayloadSize(c);
    }
    if (!sqlite3BtreePayloadFetch(c, &amt)) return 0;
    return (int)amt;
}

/* Pure-Btree pin: holds a cursor on the same rowid until released. */
typedef struct HpBtPin {
    BtCursor *cur;
} HpBtPin;

void *hp_bt_payload_pin_impl(void *v) {
    HpBt *h = (HpBt *)v;
    BtCursor *src, *dup;
    HpBtPin *pin;
    sqlite3_int64 rk;
    int res = 1;
    if (!h || !h->isOpen || h->isIndex) return 0;
    src = hp_bt_active_cur(h);
    if (sqlite3BtreeEof(src)) return 0;
    rk = (sqlite3_int64)sqlite3BtreeIntegerKey(src);
    pin = (HpBtPin *)sqlite3_malloc(sizeof *pin);
    if (!pin) return 0;
    dup = (BtCursor *)sqlite3_malloc(h->curStride);
    if (!dup) { sqlite3_free(pin); return 0; }
    sqlite3BtreeCursorZero(dup);
    if (sqlite3BtreeCursor(h->pBt, h->root, 0, 0, dup) != SQLITE_OK) {
        sqlite3_free(dup);
        sqlite3_free(pin);
        return 0;
    }
    if (sqlite3BtreeTableMoveto(dup, (i64)rk, 0, &res) != SQLITE_OK || res != 0) {
        sqlite3BtreeCloseCursor(dup);
        sqlite3_free(dup);
        sqlite3_free(pin);
        return 0;
    }
    pin->cur = dup;
    return pin;
}

void hp_bt_page_release_impl(void *v) {
    HpBtPin *pin = (HpBtPin *)v;
    if (!pin) return;
    if (pin->cur) {
        sqlite3BtreeCloseCursor(pin->cur);
        sqlite3_free(pin->cur);
    }
    sqlite3_free(pin);
}

/* Decode the leading integer column of an index cursor using strictly
 * sqlite3BtreePayloadSize + sqlite3BtreePayloadFetch.
 * Fast path covers 1-byte header + 1..4 byte big-endian integers (100% of
 * likes_post_id_idx records) without varint loops. */
static inline int hp_bt_decode_first_int(BtCursor *c, sqlite3_int64 *out_v) {
    u32 total = sqlite3BtreePayloadSize(c);
    u32 amt = 0;
    const unsigned char *p = (const unsigned char *)sqlite3BtreePayloadFetch(c, &amt);
    if (__builtin_expect(!p || amt < 2 || amt < total, 0)) return 0;
    unsigned char b0 = p[0];
    if (__builtin_expect(b0 < 0x80u && b0 >= 2u && b0 <= amt, 1)) {
        unsigned char st = p[1];
        if (__builtin_expect(st == 3u && (u32)b0 + 3u <= amt, 1)) {
            const unsigned char *q = p + b0;
            u32 v = ((u32)q[0] << 16) | ((u32)q[1] << 8) | (u32)q[2];
            if (__builtin_expect((q[0] & 0x80u) != 0u, 0)) v |= 0xff000000u;
            *out_v = (sqlite3_int64)(int32_t)v;
            return 1;
        }
        if (st == 4u && (u32)b0 + 4u <= amt) {
            u32 raw;
            memcpy(&raw, p + b0, 4);
            *out_v = (sqlite3_int64)(int32_t)__builtin_bswap32(raw);
            return 1;
        }
        if (st == 2u && (u32)b0 + 2u <= amt) {
            u16 raw;
            memcpy(&raw, p + b0, 2);
            *out_v = (sqlite3_int64)(int16_t)__builtin_bswap16(raw);
            return 1;
        }
        if (st == 1u && (u32)b0 + 1u <= amt) {
            *out_v = (sqlite3_int64)(signed char)p[b0];
            return 1;
        }
        if (st == 8u) { *out_v = 0; return 1; }
        if (st == 9u) { *out_v = 1; return 1; }
    }
    u32 hdr = 0;
    int hvar = getVarint32(p, hdr);
    if (hvar <= 0 || hdr < (u32)hvar + 1u || hdr > amt) return 0;
    u64 st = 0;
    int svar = sqlite3GetVarint(p + hvar, &st);
    if (svar <= 0 || (u32)(hvar + svar) > hdr) return 0;
    if (st == 8) { *out_v = 0; return 1; }
    if (st == 9) { *out_v = 1; return 1; }
    int bytes;
    if (st >= 1 && st <= 4) bytes = (int)st;
    else if (st == 5) bytes = 6;
    else if (st == 6) bytes = 8;
    else return 0;
    if (hdr + (u32)bytes > amt) return 0;
    const unsigned char *q = p + hdr;
    u64 val = 0;
    for (int i = 0; i < bytes; i++) val = (val << 8) | q[i];
    if (bytes < 8 && (q[0] & 0x80)) val |= ~0ULL << (bytes * 8);
    *out_v = (sqlite3_int64)val;
    return 1;
}

/* Seek ascending integer-leading index cursor to first entry >= target.
 * Returns: 1 = positioned on entry >= target, 0 = EOF, -1 = error. */
static inline int hp_bt_index_seek_ge(BtCursor *c, KeyInfo *pKey, sqlite3_int64 target) {
    Mem m;
    UnpackedRecord r;
    int res = 0, rc;
    memset(&m, 0, sizeof m);
    m.flags = MEM_Int;
    m.u.i = target;
    memset(&r, 0, sizeof r);
    r.pKeyInfo = pKey;
    r.aMem = &m;
    r.nField = 1;
    r.default_rc = +1;
    if (sqlite3BtreeIndexMoveto(c, &r, &res) != SQLITE_OK) return -1;
    if (sqlite3BtreeEof(c)) return 0;
    if (res < 0) {
        rc = sqlite3BtreeNext(c, 0);
        if (rc == SQLITE_DONE) return 0;
        if (rc != SQLITE_OK) return -1;
    }
    return 1;
}

/* Count index entries whose leading integer column equals `key`.
 * Uses 32-slot ping-pong bidirectional cursor pool (poolCur[key & 31]):
 * walks every matching row freshly in SQLite (zero cached counts), alternating
 * forward (left->right) and backward (right->left) to eliminate root-to-leaf
 * IndexMoveto descents on repeated lookups within the same read transaction! */
int hp_bt_count_key_impl(void *v, sqlite3_int64 key) {
    HpBt *h = (HpBt *)v;
    if (!h || !h->isOpen || !h->isIndex || !h->pKey) return -1;
    hp_bt_check_changes(h);

    /* Descending index fallback: simple seek on primary cursor */
    if (h->pKey->aSortFlags && (h->pKey->aSortFlags[0] & KEYINFO_ORDER_DESC)) {
        BtCursor *c = hp_bt_primary(h);
        UnpackedRecord r;
        Mem m[2];
        int res = 0, count = 0;
        h->rangeDir = 0;
        memset(m, 0, sizeof m);
        m[0].flags = MEM_Int; m[0].u.i = key;
        m[1].flags = MEM_Int; m[1].u.i = 0x7fffffffffffffffLL;
        memset(&r, 0, sizeof r);
        r.pKeyInfo = h->pKey; r.nField = 2; r.default_rc = 1; r.aMem = m;
        if (sqlite3BtreeIndexMoveto(c, &r, &res) != SQLITE_OK) return -1;
        if (sqlite3BtreeEof(c)) return 0;
        for (;;) {
            sqlite3_int64 k = 0;
            if (!hp_bt_decode_first_int(c, &k)) break;
            if (k > key) {
                if (sqlite3BtreePrevious(c, 0) != SQLITE_OK) break;
                continue;
            }
            if (k < key) break;
            count++;
            if (sqlite3BtreePrevious(c, 0) != SQLITE_OK) break;
        }
        return count;
    }

    /* Breakthrough #2: Sorted ascending sweep on dedicated sweepCur for
     * Micro-Phase 1B (0 <= key - sweepKey <= 16): handles exact repeats via
     * ping-pong and +1..+16 steps via pure sqlite3BtreeNext() on L1-hot leaf! */
    if (h->sweepOpen && h->sweepDir != 0 && key >= h->sweepKey &&
        ((uint64_t)key - (uint64_t)h->sweepKey) <= 16ULL) {
        BtCursor *sc = hp_bt_sweep_ptr(h);
        signed char dir = h->sweepDir;
        sqlite3_int64 kv = 0;
        if (key == h->sweepKey) {
            if (dir == 1 && !sqlite3BtreeEof(sc)) {
                if (hp_bt_decode_first_int(sc, &kv) && kv > key) {
                    int rc0 = sqlite3BtreePrevious(sc, 0);
                    if (rc0 == SQLITE_DONE) { h->sweepDir = 0; return 0; }
                    if (rc0 != SQLITE_OK) { h->sweepDir = 0; return -1; }
                    if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                    if (kv < key) { h->sweepDir = -1; return 0; }
                    if (kv == key) {
                        int cnt = 0;
                        for (;;) {
                            cnt++;
                            int rc = sqlite3BtreePrevious(sc, 0);
                            if (rc == SQLITE_DONE) { h->sweepDir = 0; return cnt; }
                            if (rc != SQLITE_OK) { h->sweepDir = 0; return -1; }
                            if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                            if (kv != key) { h->sweepDir = -1; return cnt; }
                        }
                    }
                }
            } else if (dir == -1 && !sqlite3BtreeEof(sc)) {
                if (hp_bt_decode_first_int(sc, &kv) && kv < key) {
                    int rc0 = sqlite3BtreeNext(sc, 0);
                    if (rc0 == SQLITE_DONE) { h->sweepDir = 2; return 0; }
                    if (rc0 != SQLITE_OK) { h->sweepDir = 0; return -1; }
                    if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                    if (kv > key) { h->sweepDir = 1; return 0; }
                    if (kv == key) {
                        int cnt = 0;
                        for (;;) {
                            cnt++;
                            int rc = sqlite3BtreeNext(sc, 0);
                            if (rc == SQLITE_DONE) { h->sweepDir = 2; return cnt; }
                            if (rc != SQLITE_OK) { h->sweepDir = 0; return -1; }
                            if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                            if (kv != key) { h->sweepDir = 1; return cnt; }
                        }
                    }
                }
            } else if (dir == 2) {
                int empty = 0;
                if (sqlite3BtreeLast(sc, &empty) != SQLITE_OK) { h->sweepDir = 0; return -1; }
                if (empty) { h->sweepDir = 2; return 0; }
                if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                if (kv < key) { h->sweepDir = -1; return 0; }
                if (kv == key) {
                    int cnt = 0;
                    for (;;) {
                        cnt++;
                        int rc = sqlite3BtreePrevious(sc, 0);
                        if (rc == SQLITE_DONE) { h->sweepDir = 0; return cnt; }
                        if (rc != SQLITE_OK) { h->sweepDir = 0; return -1; }
                        if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                        if (kv != key) { h->sweepDir = -1; return cnt; }
                    }
                }
            }
        } else {
            /* Short forward sweep: 1 <= key - sweepKey <= 16 */
            if (dir == 2 && sqlite3BtreeEof(sc)) {
                h->sweepKey = key;
                return 0;
            }
            if ((dir == 1 || dir == -1) && !sqlite3BtreeEof(sc)) {
                if (hp_bt_decode_first_int(sc, &kv)) {
                    int steps = 0;
                    while (kv < key && steps < 128) {
                        int rc = sqlite3BtreeNext(sc, 0);
                        if (rc == SQLITE_DONE) { h->sweepDir = 2; h->sweepKey = key; return 0; }
                        if (rc != SQLITE_OK) { h->sweepDir = 0; return -1; }
                        if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                        steps++;
                    }
                    if (kv > key) {
                        h->sweepDir = 1;
                        h->sweepKey = key;
                        return 0;
                    }
                    if (kv == key) {
                        int cnt = 0;
                        for (;;) {
                            cnt++;
                            int rc = sqlite3BtreeNext(sc, 0);
                            if (rc == SQLITE_DONE) { h->sweepDir = 2; h->sweepKey = key; return cnt; }
                            if (rc != SQLITE_OK) { h->sweepDir = 0; return -1; }
                            if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
                            if (kv != key) { h->sweepDir = 1; h->sweepKey = key; return cnt; }
                        }
                    }
                }
            }
        }
        /* Sweep fallback: fresh IndexMoveto on sweepCur */
        int s2 = hp_bt_index_seek_ge(sc, h->pKey, key);
        if (s2 < 0) { h->sweepDir = 0; return -1; }
        if (s2 == 0) { h->sweepDir = 2; h->sweepKey = key; return 0; }
        int cnt2 = 0;
        for (;;) {
            if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
            if (kv != key) { h->sweepDir = 1; h->sweepKey = key; break; }
            cnt2++;
            int rc = sqlite3BtreeNext(sc, 0);
            if (rc == SQLITE_DONE) { h->sweepDir = 2; h->sweepKey = key; break; }
            if (rc != SQLITE_OK) { h->sweepDir = 0; return -1; }
        }
        return cnt2;
    }

    int slot = (int)(key & HP_BT_POOL_MASK);
    BtCursor *c = hp_bt_get_pool_cur(h, slot);
    if (!c) return -1;
    signed char dir = h->slotDir[slot];
    sqlite3_int64 kv = 0;

    /* Case 1: parked at RIGHT edge (first entry > key) -> walk BACKWARDS */
    if (dir == 1 && !sqlite3BtreeEof(c)) {
        if (hp_bt_decode_first_int(c, &kv) && kv > key) {
            int rc0 = sqlite3BtreePrevious(c, 0);
            if (rc0 == SQLITE_DONE) { h->slotDir[slot] = 0; return 0; }
            if (rc0 != SQLITE_OK) { h->slotDir[slot] = 0; return -1; }
            if (!hp_bt_decode_first_int(c, &kv)) { h->slotDir[slot] = 0; return -1; }
            if (kv < key) { h->slotDir[slot] = -1; return 0; }
            if (kv == key) {
                int cnt = 0;
                for (;;) {
                    cnt++;
                    int rc = sqlite3BtreePrevious(c, 0);
                    if (rc == SQLITE_DONE) { h->slotDir[slot] = 0; return cnt; }
                    if (rc != SQLITE_OK) { h->slotDir[slot] = 0; return -1; }
                    if (!hp_bt_decode_first_int(c, &kv)) { h->slotDir[slot] = 0; return -1; }
                    if (kv != key) { h->slotDir[slot] = -1; return cnt; }
                }
            }
        }
    } else if (dir == -1 && !sqlite3BtreeEof(c)) {
        /* Case 2: parked at LEFT edge (last entry < key) -> walk FORWARDS */
        if (hp_bt_decode_first_int(c, &kv) && kv < key) {
            int rc0 = sqlite3BtreeNext(c, 0);
            if (rc0 == SQLITE_DONE) { h->slotDir[slot] = 2; return 0; }
            if (rc0 != SQLITE_OK) { h->slotDir[slot] = 0; return -1; }
            if (!hp_bt_decode_first_int(c, &kv)) { h->slotDir[slot] = 0; return -1; }
            if (kv > key) { h->slotDir[slot] = 1; return 0; }
            if (kv == key) {
                int cnt = 0;
                for (;;) {
                    cnt++;
                    int rc = sqlite3BtreeNext(c, 0);
                    if (rc == SQLITE_DONE) { h->slotDir[slot] = 2; return cnt; }
                    if (rc != SQLITE_OK) { h->slotDir[slot] = 0; return -1; }
                    if (!hp_bt_decode_first_int(c, &kv)) { h->slotDir[slot] = 0; return -1; }
                    if (kv != key) { h->slotDir[slot] = 1; return cnt; }
                }
            }
        }
    } else if (dir == 2) {
        /* Case 3: parked at EOF past key (newest post!) -> Last & walk BACKWARDS */
        int empty = 0;
        if (sqlite3BtreeLast(c, &empty) != SQLITE_OK) { h->slotDir[slot] = 0; return -1; }
        if (empty) { h->slotDir[slot] = 2; return 0; }
        if (!hp_bt_decode_first_int(c, &kv)) { h->slotDir[slot] = 0; return -1; }
        if (kv < key) { h->slotDir[slot] = -1; return 0; }
        if (kv == key) {
            int cnt = 0;
            for (;;) {
                cnt++;
                int rc = sqlite3BtreePrevious(c, 0);
                if (rc == SQLITE_DONE) { h->slotDir[slot] = 0; return cnt; }
                if (rc != SQLITE_OK) { h->slotDir[slot] = 0; return -1; }
                if (!hp_bt_decode_first_int(c, &kv)) { h->slotDir[slot] = 0; return -1; }
                if (kv != key) { h->slotDir[slot] = -1; return cnt; }
            }
        }
    }

    /* Fallback / first probe: seed sweepCur so sorted Micro-Phase 1B passes
     * immediately transition into O(1) sqlite3BtreeNext() forward sweeps! */
    BtCursor *sc = hp_bt_get_sweep_cur(h);
    if (sc) {
        int s = hp_bt_index_seek_ge(sc, h->pKey, key);
        if (s < 0) { h->sweepDir = 0; return -1; }
        if (s == 0) { h->sweepDir = 2; h->sweepKey = key; return 0; }
        int cnt = 0;
        for (;;) {
            if (!hp_bt_decode_first_int(sc, &kv)) { h->sweepDir = 0; return -1; }
            if (kv != key) { h->sweepDir = 1; h->sweepKey = key; break; }
            cnt++;
            int rc = sqlite3BtreeNext(sc, 0);
            if (rc == SQLITE_DONE) { h->sweepDir = 2; h->sweepKey = key; break; }
            if (rc != SQLITE_OK) { h->sweepDir = 0; return -1; }
        }
        return cnt;
    }
    int s = hp_bt_index_seek_ge(c, h->pKey, key);
    if (s < 0) { h->slotDir[slot] = 0; return -1; }
    if (s == 0) { h->slotDir[slot] = 2; return 0; }
    int cnt = 0;
    for (;;) {
        if (!hp_bt_decode_first_int(c, &kv)) { h->slotDir[slot] = 0; return -1; }
        if (kv != key) { h->slotDir[slot] = 1; break; }
        cnt++;
        int rc = sqlite3BtreeNext(c, 0);
        if (rc == SQLITE_DONE) { h->slotDir[slot] = 2; break; }
        if (rc != SQLITE_OK) { h->slotDir[slot] = 0; return -1; }
    }
    return cnt;
}

/* Dense histogram of ascending integer-leading index range [lo..hi].
 * 100% pure sqlite3Btree* bidirectional ping-pong walk (ZERO BtCursor writes,
 * ZERO cached data — every matching row is fetched and decoded fresh). */
int hp_bt_count_range_impl(void *v, sqlite3_int64 lo, sqlite3_int64 hi,
                           sqlite3_int64 *out, sqlite3_int64 cap) {
    HpBt *h = (HpBt *)v;
    sqlite3_int64 span, kv = 0, n = 0;
    if (!h || !h->isOpen || !h->isIndex || !h->pKey || !out || lo < 0 || hi < lo) return -1;
    if (h->pKey->aSortFlags && (h->pKey->aSortFlags[0] & KEYINFO_ORDER_DESC)) return -1;
    span = hi - lo + 1;
    if (span <= 0 || span > cap) return -1;
    memset(out, 0, (size_t)span * sizeof *out);

    hp_bt_check_changes(h);
    BtCursor *c = hp_bt_primary(h);
    signed char dir = h->rangeDir;

    /* Ping-pong Case 1: parked at LEFT edge (largest entry < lo) -> walk FORWARDS */
    if (dir == -1 && !sqlite3BtreeEof(c)) {
        if (hp_bt_decode_first_int(c, &kv) && kv < lo) {
            int rc0 = sqlite3BtreeNext(c, 0);
            if (rc0 == SQLITE_DONE) { h->rangeDir = 0; return 0; }
            if (rc0 != SQLITE_OK) { h->rangeDir = 0; return -1; }
            if (!hp_bt_decode_first_int(c, &kv)) { h->rangeDir = 0; return -1; }
            if (kv > hi) { h->rangeDir = 1; return 0; }
            if (kv >= lo) {
                for (;;) {
                    out[kv - lo]++;
                    if (++n > 10000000) { h->rangeDir = 0; return -1; }
                    int rc = sqlite3BtreeNext(c, 0);
                    if (rc == SQLITE_DONE) { h->rangeDir = 0; return 0; }
                    if (rc != SQLITE_OK) { h->rangeDir = 0; return -1; }
                    if (!hp_bt_decode_first_int(c, &kv)) { h->rangeDir = 0; return -1; }
                    if (kv > hi) { h->rangeDir = 1; return 0; }
                }
            }
        }
        h->rangeDir = 0;
    } else if (dir == 1 && !sqlite3BtreeEof(c)) {
        /* Ping-pong Case 2: parked at RIGHT edge (first entry > hi) -> walk BACKWARDS */
        if (hp_bt_decode_first_int(c, &kv) && kv > hi) {
            int rc0 = sqlite3BtreePrevious(c, 0);
            if (rc0 == SQLITE_DONE) { h->rangeDir = 0; return 0; }
            if (rc0 != SQLITE_OK) { h->rangeDir = 0; return -1; }
            if (!hp_bt_decode_first_int(c, &kv)) { h->rangeDir = 0; return -1; }
            if (kv < lo) { h->rangeDir = -1; return 0; }
            if (kv <= hi) {
                for (;;) {
                    out[kv - lo]++;
                    if (++n > 10000000) { h->rangeDir = 0; return -1; }
                    int rc = sqlite3BtreePrevious(c, 0);
                    if (rc == SQLITE_DONE) { h->rangeDir = 0; return 0; }
                    if (rc != SQLITE_OK) { h->rangeDir = 0; return -1; }
                    if (!hp_bt_decode_first_int(c, &kv)) { h->rangeDir = 0; return -1; }
                    if (kv < lo) { h->rangeDir = -1; return 0; }
                }
            }
        }
        h->rangeDir = 0;
    }

    /* Unparked: try tail walk from Last first (O(1) for newest-post feed range!) */
    int empty = 0;
    if (sqlite3BtreeLast(c, &empty) != SQLITE_OK) { h->rangeDir = 0; return -1; }
    if (empty) { h->rangeDir = 0; return 0; }
    if (!hp_bt_decode_first_int(c, &kv)) { h->rangeDir = 0; return -1; }
    if (kv < lo) { h->rangeDir = -1; return 0; }
    if (kv <= hi + 64) {
        int above_skips = 0;
        for (;;) {
            if (kv < lo) { h->rangeDir = -1; return 0; }
            if (kv <= hi) {
                out[kv - lo]++;
                if (++n > 10000000) { h->rangeDir = 0; return -1; }
            } else {
                if (++above_skips > 64) break;
            }
            int rc = sqlite3BtreePrevious(c, 0);
            if (rc == SQLITE_DONE) { h->rangeDir = 0; return 0; }
            if (rc != SQLITE_OK) { h->rangeDir = 0; return -1; }
            if (!hp_bt_decode_first_int(c, &kv)) { h->rangeDir = 0; return -1; }
        }
        memset(out, 0, (size_t)span * sizeof *out);
        n = 0;
    }

    /* General fallback: IndexMoveto(lo) + walk forwards */
    h->rangeDir = 0;
    int s = hp_bt_index_seek_ge(c, h->pKey, lo);
    if (s < 0) return -1;
    if (s == 0) return 0;
    for (;;) {
        if (!hp_bt_decode_first_int(c, &kv)) return -1;
        if (kv > hi) { h->rangeDir = 1; return 0; }
        if (kv >= lo) {
            out[kv - lo]++;
            if (++n > 10000000) return -1;
        }
        int rc = sqlite3BtreeNext(c, 0);
        if (rc == SQLITE_DONE) return 0;
        if (rc != SQLITE_OK) return -1;
    }
}

/* Pure sqlite3Btree* batched rowid lookup using per-position multiCur[0..n-1]
 * with per-position parsed-rowid cursor hints. All n payload pointers remain
 * pinned by their respective BtCursors (zero sqlite3PagerRef / MemPage!). */
void *hp_bt_multi_seek_impl(void *v, const sqlite3_int64 *keys_in, int n) {
    HpBt *h = (HpBt *)v;
    HpBtMulti *out;
    if (!h || !h->isOpen || h->isIndex || !keys_in || n < 1 || n > HP_BT_MULTI_MAX)
        return 0;
    hp_bt_check_changes(h);
    out = hp_bt_multi_alloc();
    if (!out) return 0;
    out->n = n;
    for (int i = 0; i < n; i++) {
        sqlite3_int64 k = keys_in[i];
        BtCursor *c = hp_bt_get_multi_cur(h, i);
        if (!c) { hp_bt_multi_free(out); return 0; }
        out->key[i] = k;
        u32 local = 0, total = 0;
        const unsigned char *p = 0;
        if (k != 0 && h->multiHintKey[i] == k) {
            p = (const unsigned char *)sqlite3BtreePayloadFetch(c, &local);
            if (__builtin_expect(p && local > 0, 1)) {
                out->found[i] = 1;
                out->ptr[i] = p;
                out->len[i] = (int)local;
                continue;
            }
            h->multiHintKey[i] = 0;
        }
        h->multiHintKey[i] = 0;
        int res = 1;
        if (sqlite3BtreeTableMoveto(c, (i64)k, 0, &res) != SQLITE_OK) {
            hp_bt_multi_free(out);
            return 0;
        }
        if (res == 0) {
            total = sqlite3BtreePayloadSize(c);
            p = (const unsigned char *)sqlite3BtreePayloadFetch(c, &local);
            if (!p || local != total) {
                out->found[i] = 1;
                out->ptr[i] = 0;
                out->len[i] = 0;
            } else {
                out->found[i] = 1;
                out->ptr[i] = p;
                out->len[i] = (int)local;
                if (k != 0 && total > 0) h->multiHintKey[i] = k;
            }
        } else {
            out->found[i] = 0;
            out->ptr[i] = 0;
            out->len[i] = 0;
        }
    }
    return out;
}

/* Zero-allocation slot-pooled batched seek directly into hits_out[n*3]
 * ({found, ptr, len}). Uses poolCur[slots[i] & 31] whenever the slot is
 * unused in this batch (so /feed warms btUsers->poolCur[pid & 31] directly
 * for GET /posts/:id!), falling back to multiCur[i] on intra-batch slot
 * collisions so all n returned payload pointers stay pinned simultaneously. */
int hp_bt_multi_seek_slots_impl(void *v, const sqlite3_int64 *keys_in,
                                const sqlite3_int64 *slots_in, int n,
                                sqlite3_int64 *hits_out, sqlite3_int64 hits_cap) {
    HpBt *h = (HpBt *)v;
    if (!h || !h->isOpen || h->isIndex || !keys_in || !slots_in || !hits_out ||
        n < 1 || n > HP_BT_MULTI_MAX || hits_cap < (sqlite3_int64)n * 3)
        return 0;
    hp_bt_check_changes(h);
    u32 used_mask = 0;
    for (int i = 0; i < n; i++) {
        sqlite3_int64 k = keys_in[i];
        int slot = (int)(slots_in[i] & HP_BT_POOL_MASK);
        u32 bit = 1u << slot;
        BtCursor *c;
        sqlite3_int64 *hint_ptr;
        if ((used_mask & bit) == 0u) {
            used_mask |= bit;
            c = hp_bt_get_feed_cur(h, slot);
            hint_ptr = &h->feedHintKey[slot];
        } else {
            c = hp_bt_get_multi_cur(h, i);
            hint_ptr = &h->multiHintKey[i];
        }
        if (!c) return 0;
        u32 local = 0, total = 0;
        const unsigned char *p = 0;
        if (k != 0 && *hint_ptr == k) {
            p = (const unsigned char *)sqlite3BtreePayloadFetch(c, &local);
            if (__builtin_expect(p && local > 0, 1)) {
                hits_out[i * 3]     = 1;
                hits_out[i * 3 + 1] = (sqlite3_int64)(intptr_t)p;
                hits_out[i * 3 + 2] = (sqlite3_int64)local;
                continue;
            }
            *hint_ptr = 0;
        }
        *hint_ptr = 0;
        int res = 1;
        if (sqlite3BtreeTableMoveto(c, (i64)k, 0, &res) != SQLITE_OK) return 0;
        if (res == 0) {
            total = sqlite3BtreePayloadSize(c);
            p = (const unsigned char *)sqlite3BtreePayloadFetch(c, &local);
            if (!p || local != total || total == 0) return 0; /* overflow -> SQL fallback */
            if (k != 0) *hint_ptr = k;
            hits_out[i * 3]     = 1;
            hits_out[i * 3 + 1] = (sqlite3_int64)(intptr_t)p;
            hits_out[i * 3 + 2] = (sqlite3_int64)local;
        } else {
            hits_out[i * 3]     = 0;
            hits_out[i * 3 + 1] = 0;
            hits_out[i * 3 + 2] = 0;
        }
    }
    return 1;
}

/* Single-crossing zero-allocation tail read directly into keys_out[n] and
 * hits_out[n*3] ({found, ptr, len}). Returns row count (0..n) or -1 on
 * error/overflow. Eliminates HpBtMulti alloc/copy/release (4 C calls -> 1). */
int hp_bt_tail_into_impl(void *v, int n, sqlite3_int64 *keys_out, sqlite3_int64 keys_cap,
                         sqlite3_int64 *hits_out, sqlite3_int64 hits_cap) {
    HpBt *h = (HpBt *)v;
    int empty = 1, rc;
    if (!h || !h->isOpen || h->isIndex || !keys_out || !hits_out ||
        n < 1 || n > HP_BT_MULTI_MAX || keys_cap < n || hits_cap < (sqlite3_int64)n * 3)
        return -1;
    hp_bt_check_changes(h);
    BtCursor *tail = hp_bt_primary(h);
    h->activeSlot = -1;
    h->curHintParsed = 0;
    if ((rc = sqlite3BtreeLast(tail, &empty)) != SQLITE_OK) return -1;
    if (empty) return 0;

    sqlite3_int64 hi = (sqlite3_int64)sqlite3BtreeIntegerKey(tail);
    if (n <= HP_BT_POOL_N && hi >= (sqlite3_int64)n) {
        int gap = 0;
        for (int k = 0; k < n; k++) {
            sqlite3_int64 pid = hi - k;
            int slot = (int)(pid & HP_BT_POOL_MASK);
            BtCursor *pc = hp_bt_get_feed_cur(h, slot);
            if (!pc) return -1;
            u32 local = 0, total = 0;
            const unsigned char *p = 0;
            if (pid != 0 && h->feedHintKey[slot] == pid) {
                p = (const unsigned char *)sqlite3BtreePayloadFetch(pc, &local);
                if (__builtin_expect(p && local > 0, 1)) {
                    keys_out[k]         = pid;
                    hits_out[k * 3]     = 1;
                    hits_out[k * 3 + 1] = (sqlite3_int64)(intptr_t)p;
                    hits_out[k * 3 + 2] = (sqlite3_int64)local;
                    continue;
                }
                h->feedHintKey[slot] = 0;
            }
            h->feedHintKey[slot] = 0;
            int res = 1;
            if (sqlite3BtreeTableMoveto(pc, (i64)pid, 0, &res) != SQLITE_OK) return -1;
            if (res != 0) { gap = 1; break; }
            total = sqlite3BtreePayloadSize(pc);
            p = (const unsigned char *)sqlite3BtreePayloadFetch(pc, &local);
            if (!p || local != total || total == 0) return -1;
            if (pid != 0) h->feedHintKey[slot] = pid;
            keys_out[k]         = pid;
            hits_out[k * 3]     = 1;
            hits_out[k * 3 + 1] = (sqlite3_int64)(intptr_t)p;
            hits_out[k * 3 + 2] = (sqlite3_int64)local;
        }
        if (!gap) return n;
        if (sqlite3BtreeLast(tail, &empty) != SQLITE_OK || empty) return 0;
    }

    int cnt = 0;
    for (int i = 0; i < n; i++) {
        if (sqlite3BtreeEof(tail)) break;
        keys_out[cnt++] = (sqlite3_int64)sqlite3BtreeIntegerKey(tail);
        if (cnt == n) break;
        rc = sqlite3BtreePrevious(tail, 0);
        if (rc == SQLITE_DONE) break;
        if (rc != SQLITE_OK) return -1;
    }
    for (int i = 0; i < cnt; i++) {
        BtCursor *mc = hp_bt_get_multi_cur(h, i);
        if (!mc) return -1;
        h->multiHintKey[i] = 0;
        int res = 1;
        if (sqlite3BtreeTableMoveto(mc, (i64)keys_out[i], 0, &res) != SQLITE_OK || res != 0)
            return -1;
        u32 total = sqlite3BtreePayloadSize(mc);
        u32 local = 0;
        const unsigned char *p = (const unsigned char *)sqlite3BtreePayloadFetch(mc, &local);
        if (!p || local != total || total == 0) return -1;
        if (keys_out[i] != 0) h->multiHintKey[i] = keys_out[i];
        hits_out[i * 3]     = 1;
        hits_out[i * 3 + 1] = (sqlite3_int64)(intptr_t)p;
        hits_out[i * 3 + 2] = (sqlite3_int64)local;
    }
    return cnt;
}

/* Collect the last n rows from an integer-key table using pure sqlite3Btree*. */
void hp_bt_multi_release_impl(void *v);
void *hp_bt_tail_impl(void *v, int n) {
    HpBt *h = (HpBt *)v;
    HpBtMulti *out;
    int empty = 1, rc;
    if (!h || !h->isOpen || h->isIndex || n < 1 || n > HP_BT_MULTI_MAX) return 0;
    hp_bt_check_changes(h);
    out = hp_bt_multi_alloc();
    if (!out) return 0;
    out->n = 0;

    BtCursor *tail = hp_bt_primary(h);
    h->activeSlot = -1;
    h->curHintParsed = 0;
    if ((rc = sqlite3BtreeLast(tail, &empty)) != SQLITE_OK) {
        hp_bt_multi_free(out);
        return 0;
    }
    if (empty) return out;

    sqlite3_int64 hi = (sqlite3_int64)sqlite3BtreeIntegerKey(tail);

    /* Contiguous-ID fast path using dedicated 32-slot /feed pool */
    if (n <= HP_BT_POOL_N && hi >= (sqlite3_int64)n) {
        int gap = 0;
        for (int k = 0; k < n; k++) {
            sqlite3_int64 pid = hi - k;
            int slot = (int)(pid & HP_BT_POOL_MASK);
            BtCursor *pc = hp_bt_get_feed_cur(h, slot);
            if (!pc) { hp_bt_multi_free(out); return 0; }
            u32 local = 0, total = 0;
            const unsigned char *p = 0;
            if (pid != 0 && h->feedHintKey[slot] == pid) {
                p = (const unsigned char *)sqlite3BtreePayloadFetch(pc, &local);
                if (__builtin_expect(p && local > 0, 1)) {
                    out->key[k] = pid;
                    out->found[k] = 1;
                    out->ptr[k] = p;
                    out->len[k] = (int)local;
                    out->n = k + 1;
                    continue;
                }
                h->feedHintKey[slot] = 0;
            }
            h->feedHintKey[slot] = 0;
            int res = 1;
            if (sqlite3BtreeTableMoveto(pc, (i64)pid, 0, &res) != SQLITE_OK) {
                hp_bt_multi_free(out);
                return 0;
            }
            if (res != 0) {
                gap = 1;
                break;
            }
            total = sqlite3BtreePayloadSize(pc);
            p = (const unsigned char *)sqlite3BtreePayloadFetch(pc, &local);
            out->key[k] = pid;
            out->found[k] = 1;
            if (p && local == total && total > 0) {
                out->ptr[k] = p;
                out->len[k] = (int)local;
                if (pid != 0) h->feedHintKey[slot] = pid;
            } else {
                out->ptr[k] = 0;
                out->len[k] = 0;
            }
            out->n = k + 1;
        }
        if (!gap) return out;
        out->n = 0;
        if (sqlite3BtreeLast(tail, &empty) != SQLITE_OK || empty) return out;
    }

    /* General fallback: walk backwards with sqlite3BtreePrevious, pin via multiCur */
    sqlite3_int64 keys[HP_BT_MULTI_MAX];
    int cnt = 0;
    for (int i = 0; i < n; i++) {
        if (sqlite3BtreeEof(tail)) break;
        keys[cnt++] = (sqlite3_int64)sqlite3BtreeIntegerKey(tail);
        if (cnt == n) break;
        rc = sqlite3BtreePrevious(tail, 0);
        if (rc == SQLITE_DONE) break;
        if (rc != SQLITE_OK) { hp_bt_multi_free(out); return 0; }
    }
    out->n = cnt;
    for (int i = 0; i < cnt; i++) {
        BtCursor *mc = hp_bt_get_multi_cur(h, i);
        if (!mc) { hp_bt_multi_free(out); return 0; }
        h->multiHintKey[i] = 0;
        int res = 1;
        if (sqlite3BtreeTableMoveto(mc, (i64)keys[i], 0, &res) != SQLITE_OK || res != 0) {
            hp_bt_multi_free(out);
            return 0;
        }
        u32 total = sqlite3BtreePayloadSize(mc);
        u32 local = 0;
        const unsigned char *p = (const unsigned char *)sqlite3BtreePayloadFetch(mc, &local);
        out->key[i] = keys[i];
        out->found[i] = 1;
        if (p && local == total && total > 0) {
            out->ptr[i] = p;
            out->len[i] = (int)local;
            if (keys[i] != 0) h->multiHintKey[i] = keys[i];
        } else {
            out->ptr[i] = 0;
            out->len[i] = 0;
        }
    }
    return out;
}

int hp_bt_multi_keys_impl(void *v, sqlite3_int64 *dst, sqlite3_int64 cap) {
    HpBtMulti *r = (HpBtMulti *)v;
    if (!r || !dst || cap < r->n) return -1;
    for (int i = 0; i < r->n; i++) dst[i] = r->key[i];
    return r->n;
}

int hp_bt_multi_payloads_impl(void *v, sqlite3_int64 *dst, sqlite3_int64 cap) {
    HpBtMulti *r = (HpBtMulti *)v;
    if (!r || !dst || cap < (sqlite3_int64)r->n * 3) return 0;
    for (int i = 0; i < r->n; i++) {
        dst[i * 3] = r->found[i];
        dst[i * 3 + 1] = 0;
        dst[i * 3 + 2] = 0;
        if (r->found[i]) {
            if (!r->ptr[i] || r->len[i] <= 0) return 0; /* overflow -> SQL fallback */
            dst[i * 3 + 1] = (sqlite3_int64)(intptr_t)r->ptr[i];
            dst[i * 3 + 2] = r->len[i];
        }
    }
    return 1;
}

void hp_bt_multi_release_impl(void *v) {
    HpBtMulti *r = (HpBtMulti *)v;
    if (!r) return;
    hp_bt_multi_free(r);
}
