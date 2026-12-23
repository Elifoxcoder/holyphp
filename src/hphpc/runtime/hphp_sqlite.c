/* hphp_sqlite.c — the generic SQLite binding, 2 GB memory-wall immunity
 * (THP SQLITE_CONFIG_PAGECACHE + PCACHE2 xRekey + persistent-fd fadvise),
 * WAL-coalescing VFS, streaming checkpoint VFS + background PASSIVE worker
 * with sync_file_range + WAL byte eviction, and pure B-tree cursor bindings.
 */
#if !defined(_WIN32)
#define _DEFAULT_SOURCE 1
#define _GNU_SOURCE 1
#endif
#include "hphp_modules.h"
#include <sqlite3.h>

#if !defined(_WIN32)
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#ifndef MADV_HUGEPAGE
#define MADV_HUGEPAGE 14
#endif
#ifndef MADV_COLLAPSE
#define MADV_COLLAPSE 25
#endif
#ifndef SYNC_FILE_RANGE_WAIT_BEFORE
#define SYNC_FILE_RANGE_WAIT_BEFORE 1
#endif
#ifndef SYNC_FILE_RANGE_WRITE
#define SYNC_FILE_RANGE_WRITE 2
#endif
#ifdef HP_PGO_GEN_DUMP
extern void __gcov_dump(void);
static void hp_pgo_sig_handler(int sig) {
    (void)sig;
    __gcov_dump();
    _exit(0);
}
__attribute__((constructor))
static void hp_pgo_install_sig(void) {
    signal(SIGTERM, hp_pgo_sig_handler);
    signal(SIGINT, hp_pgo_sig_handler);
}
#endif
#endif

static sqlite3 *hp_sqlite_db(hval v) {
    return (sqlite3 *)(intptr_t)hp_val_to_int(v);
}
static sqlite3_stmt *hp_sqlite_stmt(hval v) {
    return (sqlite3_stmt *)(intptr_t)hp_val_to_int(v);
}

/* Optional, generic SQLite/runtime diagnostics. The counters are only timed
 * when HPHP_DIAG=1; ordinary sqlite_step/exec calls take one cached branch. */
static uint64_t hp_sql_step_ns, hp_sql_read_ns, hp_sql_write_ns, hp_sql_txn_ns;
static uint64_t hp_sql_exec_ns, hp_sql_step_calls, hp_sql_exec_calls, hp_sql_busy;

static bool hp_sql_prefix(const char *s, const char *kw) {
    if (!s) return false;
    while (isspace((unsigned char)*s)) s++;
    while (*kw) {
        if (tolower((unsigned char)*s++) != tolower((unsigned char)*kw++)) return false;
    }
    return !isalnum((unsigned char)*s) && *s != '_';
}

static int hp_sqlite_step_timed(sqlite3_stmt *st) {
    if (__builtin_expect(!st, 0)) return SQLITE_MISUSE;
    bool diag = hp_diag_enabled();
    if (__builtin_expect(!diag, 1)) return sqlite3_step(st);
    uint64_t t0 = hp_diag_now_ns();
    int rc = sqlite3_step(st);
    uint64_t t1 = hp_diag_now_ns();
    uint64_t dt = t1 >= t0 ? t1 - t0 : 0;
    const char *sql = sqlite3_sql(st);
    hp_sql_step_ns += dt;
    hp_sql_step_calls++;
    if (hp_sql_prefix(sql, "BEGIN") || hp_sql_prefix(sql, "COMMIT") ||
        hp_sql_prefix(sql, "ROLLBACK")) hp_sql_txn_ns += dt;
    else if (sqlite3_stmt_readonly(st)) hp_sql_read_ns += dt;
    else hp_sql_write_ns += dt;
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED ||
        rc == SQLITE_BUSY_SNAPSHOT || rc == SQLITE_LOCKED_SHAREDCACHE)
        hp_sql_busy++;
    return rc;
}

/* ==== Breakthrough #1: Full Custom SQLITE_CONFIG_PCACHE2 Direct-Mapped L2
 * Page Table + L1 Bitset CLOCK Cache (backed by 25 x 2 MiB THP slab) ====
 *
 * Replaces SQLite's default pcache1 hash-chain + DRAM LRU list with:
 *   - Direct-mapped L2 page table uint16_t direct[131072] (256 KiB -> L2 resident)
 *   - Dedicated 1-slot register for 4K lock-byte temp key 262145 (O(1) xTruncate)
 *   - L1-resident bitset CLOCK eviction (pin_bits + ref_bits + free_bits: ~4.5 KiB)
 *     -> xFetch hit = 1 L2 load + 2 L1 bit sets (~6 instrs, 0 hashing, 0 mutexes!)
 *     -> xUnpin     = 1 L1 bit clear (~4 instrs!)
 *     -> eviction   = tzcnt over (~(pin|free) & ~ref)
 *   - Secondary purgeable 4K caches (background checkpointer) get a thread-private
 *     64-slot slab + L1 hash table (zero lock contention with main conn!).
 *   - Non-purgeable (:memory:/temp) or non-4K caches delegate cleanly to stock pcache1.
 * Set HPHP_CUSTOM_PCACHE2=0 to fall back to stock pcache1 + xRekey shim for A/B. */
#define HP_PC_MAGIC_FAST     0x48505043u
#define HP_PC_MAGIC_FALLBACK 0x48505046u
#define HP_PC_DIRECT_CAP     131072u     /* 256 KiB uint16_t table = 512 MiB DB */
#define HP_PC_DIRECT_EMPTY   0xFFFFu
#define HP_PC_DIRECT_OVF     0xFFFEu
#define HP_PC_LOCK_KEY       262145u     /* (0x40000000 / 4096) + 1 */
#define HP_PC_HEAP_IDX       0xFFFFFFFFu

typedef struct {
    sqlite3_pcache_page page;            /* MUST be at offset 0 */
    uint32_t key;
    uint32_t idx;                        /* 0..max_slots-1, or HP_PC_HEAP_IDX */
} HpPcSlot;

typedef struct {
    uint32_t key;
    uint8_t state;                       /* 0=empty, 1=used, 2=tombstone */
    HpPcSlot *slot;
} HpPcOvfEntry;

typedef struct {
    /* Cache line 0 (64 B exact): every field read/written on hot xFetch & xUnpin */
    uint32_t magic;
    uint32_t direct_cap;
    uint16_t *direct;
    unsigned char *slot_base;            /* slab + hdr_off */
    uint64_t *pin_bits;
    uint64_t *ref_lo;                    /* 2-bit saturating CLOCK low bit */
    uint64_t *ref_hi;                    /* 2-bit saturating CLOCK high bit */
    uint32_t slot_stride;
    uint32_t cache_limit;
    uint32_t n_used;
    uint32_t max_slots;
    /* Cache line 1+: eviction / overflow / teardown metadata */
    uint64_t *free_bits;
    unsigned char *slab;
    size_t hdr_off;
    int is_thp_slab;
    int sz_page;
    int sz_extra;
    uint32_t ovf_heap_used;
    uint32_t n_words;
    uint32_t clock_word;
    uint32_t free_hint;
    uint32_t max_key;
    uint16_t temp_lock_slot;
    HpPcOvfEntry *ovf;
    uint32_t ovf_cap;
    uint32_t ovf_used;
    uint32_t ovf_tomb;
} HpPcache;

typedef struct {
    uint32_t magic;
    sqlite3_pcache *inner;
} HpPcacheFallback;

static sqlite3_pcache_methods2 hp_pc_default_methods;
static sqlite3_pcache_methods2 hp_pc_methods;
static void (*hp_pc_base_rekey)(sqlite3_pcache *, sqlite3_pcache_page *, unsigned, unsigned);
static unsigned hp_pc_temp_key = 0;
static int hp_sqlite_cache_configured = 0;
static int hp_sqlite_initialized = 0;

static unsigned char *hp_pc_thp_slab = NULL;
static size_t hp_pc_thp_slot_stride = 4416u;
static uint32_t hp_pc_thp_slots = 0;
static int hp_pc_thp_in_use = 0;
static int hp_pc_custom_enabled = 0;

static inline HpPcSlot *hp_pc_slot(const HpPcache *c, uint32_t idx) {
    return (HpPcSlot *)(c->slot_base + (size_t)idx * c->slot_stride);
}

static bool hp_pc_ovf_grow(HpPcache *c, uint32_t new_cap) {
    HpPcOvfEntry *nt = (HpPcOvfEntry *)calloc(new_cap, sizeof(HpPcOvfEntry));
    if (!nt) return false;
    uint32_t mask = new_cap - 1u;
    if (c->ovf) {
        for (uint32_t i = 0; i < c->ovf_cap; i++) {
            if (c->ovf[i].state == 1u) {
                uint32_t pos = (c->ovf[i].key * 2654435761u) & mask;
                while (nt[pos].state == 1u) pos = (pos + 1u) & mask;
                nt[pos] = c->ovf[i];
            }
        }
        free(c->ovf);
    }
    c->ovf = nt;
    c->ovf_cap = new_cap;
    c->ovf_tomb = 0;
    return true;
}

static HpPcSlot *hp_pc_ovf_find(const HpPcache *c, uint32_t key) {
    if (!c->ovf || c->ovf_used == 0) return NULL;
    uint32_t mask = c->ovf_cap - 1u;
    uint32_t pos = (key * 2654435761u) & mask;
    for (;;) {
        uint8_t st = c->ovf[pos].state;
        if (st == 0u) return NULL;
        if (st == 1u && c->ovf[pos].key == key) return c->ovf[pos].slot;
        pos = (pos + 1u) & mask;
    }
}

static bool hp_pc_ovf_insert(HpPcache *c, uint32_t key, HpPcSlot *slot) {
    if (!c->ovf) {
        if (!hp_pc_ovf_grow(c, 256u)) return false;
    } else if ((c->ovf_used + c->ovf_tomb + 1u) * 2u >= c->ovf_cap) {
        uint32_t target = (c->ovf_used * 4u >= c->ovf_cap) ? (c->ovf_cap * 2u) : c->ovf_cap;
        if (!hp_pc_ovf_grow(c, target)) return false;
    }
    uint32_t mask = c->ovf_cap - 1u;
    uint32_t pos = (key * 2654435761u) & mask;
    uint32_t first_tomb = 0xFFFFFFFFu;
    for (;;) {
        uint8_t st = c->ovf[pos].state;
        if (st == 0u) {
            uint32_t dst = (first_tomb != 0xFFFFFFFFu) ? first_tomb : pos;
            if (c->ovf[dst].state == 2u) c->ovf_tomb--;
            c->ovf[dst].key = key;
            c->ovf[dst].state = 1u;
            c->ovf[dst].slot = slot;
            c->ovf_used++;
            return true;
        }
        if (st == 1u && c->ovf[pos].key == key) {
            c->ovf[pos].slot = slot;
            return true;
        }
        if (st == 2u && first_tomb == 0xFFFFFFFFu) first_tomb = pos;
        pos = (pos + 1u) & mask;
    }
}

static void hp_pc_ovf_remove(HpPcache *c, uint32_t key) {
    if (!c->ovf || c->ovf_used == 0) return;
    uint32_t mask = c->ovf_cap - 1u;
    uint32_t pos = (key * 2654435761u) & mask;
    for (;;) {
        uint8_t st = c->ovf[pos].state;
        if (st == 0u) return;
        if (st == 1u && c->ovf[pos].key == key) {
            c->ovf[pos].state = 2u;
            c->ovf[pos].slot = NULL;
            c->ovf_used--;
            c->ovf_tomb++;
            return;
        }
        pos = (pos + 1u) & mask;
    }
}

static inline void hp_pc_map_remove(HpPcache *c, uint32_t key) {
    if (__builtin_expect(key < c->direct_cap, 1)) {
        uint16_t cur = c->direct[key];
        c->direct[key] = HP_PC_DIRECT_EMPTY;
        if (__builtin_expect(cur == HP_PC_DIRECT_OVF, 0)) {
            hp_pc_ovf_remove(c, key);
        }
        return;
    }
    if (key == HP_PC_LOCK_KEY && c->temp_lock_slot != HP_PC_DIRECT_EMPTY) {
        c->temp_lock_slot = HP_PC_DIRECT_EMPTY;
        return;
    }
    hp_pc_ovf_remove(c, key);
}

static inline bool hp_pc_map_insert(HpPcache *c, uint32_t key, HpPcSlot *s) {
    if (__builtin_expect(key < c->direct_cap, 1)) {
        if (__builtin_expect(s->idx != HP_PC_HEAP_IDX, 1)) {
            c->direct[key] = (uint16_t)s->idx;
            if (key > c->max_key) c->max_key = key;
            return true;
        }
        if (!hp_pc_ovf_insert(c, key, s)) return false;
        c->direct[key] = HP_PC_DIRECT_OVF;
        if (key > c->max_key) c->max_key = key;
        return true;
    }
    if (key == HP_PC_LOCK_KEY && s->idx != HP_PC_HEAP_IDX && c->temp_lock_slot == HP_PC_DIRECT_EMPTY) {
        c->temp_lock_slot = (uint16_t)s->idx;
        return true;
    }
    if (!hp_pc_ovf_insert(c, key, s)) return false;
    if (key != HP_PC_LOCK_KEY && key > c->max_key) c->max_key = key;
    return true;
}

static inline void hp_pc_release_slab_slot(HpPcache *c, HpPcSlot *s) {
    uint32_t idx = s->idx;
    uint32_t w = idx >> 6;
    uint64_t bit = 1ULL << (idx & 63u);
    hp_pc_map_remove(c, s->key);
    c->pin_bits[w] &= ~bit;
    c->ref_lo[w] &= ~bit;
    c->ref_hi[w] &= ~bit;
    c->free_bits[w] |= bit;
    if (w < c->free_hint) c->free_hint = w;
    c->n_used--;
}

static uint32_t hp_pc_alloc_free_slot(HpPcache *c) {
    uint32_t nw = c->n_words;
    uint32_t w = c->free_hint;
    for (uint32_t step = 0; step < nw; step++) {
        uint64_t fb = c->free_bits[w];
        if (fb != 0ULL) {
            uint32_t b = (uint32_t)__builtin_ctzll(fb);
            c->free_bits[w] = fb & (fb - 1ULL);
            c->free_hint = w;
            c->n_used++;
            return (w << 6) | b;
        }
        w = (w + 1u == nw) ? 0u : (w + 1u);
    }
    return HP_PC_HEAP_IDX;
}

/* L1-resident 2-bit saturating CLOCK victim search (64 pages/word SWAR decay + tzcnt).
 * Newly inserted pages enter at 01 (one full sweep of protection); re-referenced hot
 * pages promote to 11 and survive two full sweeps (11 -> 01 -> 00). */
static uint32_t hp_pc_clock_evict(HpPcache *c) {
    uint32_t nw = c->n_words;
    uint32_t w = c->clock_word;
    for (uint32_t pass = 0; pass < 3u; pass++) {
        for (uint32_t step = 0; step < nw; step++) {
            uint64_t avail = ~(c->pin_bits[w] | c->free_bits[w]);
            uint64_t lo = c->ref_lo[w];
            uint64_t hi = c->ref_hi[w];
            uint64_t cold = avail & ~(lo | hi);
            if (cold != 0ULL) {
                uint32_t b = (uint32_t)__builtin_ctzll(cold);
                uint32_t idx = (w << 6) | b;
                HpPcSlot *v = hp_pc_slot(c, idx);
                hp_pc_map_remove(c, v->key);
                c->clock_word = (w + 1u == nw) ? 0u : (w + 1u);
                return idx;
            }
            if (avail != 0ULL) {
                /* Branchless 64-page saturating decrement: 11->01, 01->00 */
                c->ref_lo[w] = (lo & ~avail) | (hi & avail);
                c->ref_hi[w] = hi & ~avail;
            }
            w = (w + 1u == nw) ? 0u : (w + 1u);
        }
    }
    return HP_PC_HEAP_IDX;
}

static int hp_pc2_init(void *pArg) {
    (void)pArg;
    if (hp_pc_default_methods.xInit) {
        return hp_pc_default_methods.xInit(hp_pc_default_methods.pArg);
    }
    return SQLITE_OK;
}

static void hp_pc2_shutdown(void *pArg) {
    (void)pArg;
    if (hp_pc_default_methods.xShutdown) {
        hp_pc_default_methods.xShutdown(hp_pc_default_methods.pArg);
    }
}

static sqlite3_pcache *hp_pc2_create(int szPage, int szExtra, int bPurgeable) {
    size_t hdr_off = ((size_t)szPage + (size_t)szExtra + 7u) & ~(size_t)7u;
    size_t need_stride = hdr_off + sizeof(HpPcSlot);
    if (hp_pc_custom_enabled && bPurgeable && szPage == 4096 &&
        hp_pc_thp_slab != NULL && need_stride <= hp_pc_thp_slot_stride) {
        int claim_thp = (__atomic_exchange_n(&hp_pc_thp_in_use, 1, __ATOMIC_ACQ_REL) == 0);
        uint32_t max_slots = claim_thp ? hp_pc_thp_slots : 64u;
        if (max_slots > 65530u) max_slots = 65530u;
        uint32_t n_words = (max_slots + 63u) >> 6;
        HpPcache *c = (HpPcache *)calloc(1, sizeof(HpPcache));
        if (!c) {
            if (claim_thp) __atomic_store_n(&hp_pc_thp_in_use, 0, __ATOMIC_RELEASE);
            goto fallback;
        }
        c->magic = HP_PC_MAGIC_FAST;
        c->is_thp_slab = claim_thp;
        c->sz_page = szPage;
        c->sz_extra = szExtra;
        c->slot_stride = (uint32_t)hp_pc_thp_slot_stride;
        c->hdr_off = hdr_off;
        c->max_slots = max_slots;
        c->cache_limit = max_slots;
        c->n_words = n_words;
        c->temp_lock_slot = HP_PC_DIRECT_EMPTY;
        if (claim_thp) {
            c->slab = hp_pc_thp_slab;
            c->slot_base = c->slab + hdr_off;
            c->direct_cap = HP_PC_DIRECT_CAP;
            c->direct = (uint16_t *)malloc((size_t)HP_PC_DIRECT_CAP * sizeof(uint16_t));
            if (!c->direct) goto fast_fail;
            memset(c->direct, 0xFF, (size_t)HP_PC_DIRECT_CAP * sizeof(uint16_t));
        } else {
            c->slab = (unsigned char *)malloc((size_t)max_slots * c->slot_stride);
            if (!c->slab) goto fast_fail;
            c->slot_base = c->slab + hdr_off;
            c->direct_cap = 0;
            if (!hp_pc_ovf_grow(c, 128u)) goto fast_fail;
        }
        c->pin_bits  = (uint64_t *)calloc(n_words, sizeof(uint64_t));
        c->ref_lo    = (uint64_t *)calloc(n_words, sizeof(uint64_t));
        c->ref_hi    = (uint64_t *)calloc(n_words, sizeof(uint64_t));
        c->free_bits = (uint64_t *)malloc((size_t)n_words * sizeof(uint64_t));
        if (!c->pin_bits || !c->ref_lo || !c->ref_hi || !c->free_bits) goto fast_fail;
        memset(c->free_bits, 0xFF, (size_t)n_words * sizeof(uint64_t));
        /* Mask off phantom tail bits >= max_slots so tzcnt never overflows. */
        uint32_t rem = max_slots & 63u;
        if (rem != 0u) {
            uint64_t valid_mask = (1ULL << rem) - 1ULL;
            c->free_bits[n_words - 1u] = valid_mask;
            c->pin_bits[n_words - 1u] = ~valid_mask;
        }
        for (uint32_t i = 0; i < max_slots; i++) {
            unsigned char *base = c->slab + (size_t)i * c->slot_stride;
            HpPcSlot *s = (HpPcSlot *)(base + hdr_off);
            s->page.pBuf = base;
            s->page.pExtra = base + szPage;
            s->key = 0;
            s->idx = i;
        }
        return (sqlite3_pcache *)c;

    fast_fail:
        free(c->pin_bits);
        free(c->ref_lo);
        free(c->ref_hi);
        free(c->free_bits);
        free(c->direct);
        free(c->ovf);
        if (!claim_thp) free(c->slab);
        else __atomic_store_n(&hp_pc_thp_in_use, 0, __ATOMIC_RELEASE);
        free(c);
    }

fallback:
    if (hp_pc_default_methods.xCreate) {
        sqlite3_pcache *inner = hp_pc_default_methods.xCreate(szPage, szExtra, bPurgeable);
        if (!inner) return NULL;
        HpPcacheFallback *fb = (HpPcacheFallback *)malloc(sizeof(HpPcacheFallback));
        if (!fb) {
            if (hp_pc_default_methods.xDestroy) hp_pc_default_methods.xDestroy(inner);
            return NULL;
        }
        fb->magic = HP_PC_MAGIC_FALLBACK;
        fb->inner = inner;
        return (sqlite3_pcache *)fb;
    }
    return NULL;
}

static void hp_pc2_cachesize(sqlite3_pcache *p, int nCachesize) {
    HpPcache *c = (HpPcache *)p;
    if (c->magic == HP_PC_MAGIC_FALLBACK) {
        hp_pc_default_methods.xCachesize(((HpPcacheFallback *)p)->inner, nCachesize);
        return;
    }
    uint32_t lim = (nCachesize < 10) ? 10u : (uint32_t)nCachesize;
    if (lim > c->max_slots) lim = c->max_slots;
    c->cache_limit = lim;
    while (c->n_used > c->cache_limit) {
        uint32_t idx = hp_pc_clock_evict(c);
        if (idx == HP_PC_HEAP_IDX) break;
        uint32_t w = idx >> 6;
        uint64_t bit = 1ULL << (idx & 63u);
        c->ref_lo[w] &= ~bit;
        c->ref_hi[w] &= ~bit;
        c->free_bits[w] |= bit;
        if (w < c->free_hint) c->free_hint = w;
        c->n_used--;
    }
}

static int hp_pc2_pagecount(sqlite3_pcache *p) {
    HpPcache *c = (HpPcache *)p;
    if (c->magic == HP_PC_MAGIC_FALLBACK) {
        return hp_pc_default_methods.xPagecount(((HpPcacheFallback *)p)->inner);
    }
    return (int)(c->n_used + c->ovf_heap_used);
}

static sqlite3_pcache_page *hp_pc2_fetch(sqlite3_pcache *p, unsigned key, int createFlag) {
    HpPcache *c = (HpPcache *)p;
    if (__builtin_expect(c->magic == HP_PC_MAGIC_FALLBACK, 0)) {
        return hp_pc_default_methods.xFetch(((HpPcacheFallback *)p)->inner, key, createFlag);
    }

    /* Ultra-fast hit path: 1 L2 table load + branchless 2-bit CLOCK promotion */
    if (__builtin_expect(key < c->direct_cap, 1)) {
        uint16_t idx = c->direct[key];
        if (__builtin_expect(idx < HP_PC_DIRECT_OVF, 1)) {
            uint32_t w = (uint32_t)idx >> 6;
            uint64_t bit = 1ULL << (idx & 63u);
            uint64_t lo = c->ref_lo[w];
            c->pin_bits[w] |= bit;
            c->ref_hi[w] |= (lo & bit);
            c->ref_lo[w] = lo | bit;
            return &hp_pc_slot(c, idx)->page;
        }
        if (__builtin_expect(idx == HP_PC_DIRECT_OVF, 0)) {
            HpPcSlot *os = hp_pc_ovf_find(c, key);
            if (os) return &os->page;
        }
    } else if (key == HP_PC_LOCK_KEY && c->temp_lock_slot != HP_PC_DIRECT_EMPTY) {
        uint16_t idx = c->temp_lock_slot;
        uint32_t w = (uint32_t)idx >> 6;
        uint64_t bit = 1ULL << (idx & 63u);
        uint64_t lo = c->ref_lo[w];
        c->pin_bits[w] |= bit;
        c->ref_hi[w] |= (lo & bit);
        c->ref_lo[w] = lo | bit;
        return &hp_pc_slot(c, idx)->page;
    } else {
        HpPcSlot *os = hp_pc_ovf_find(c, key);
        if (os) {
            if (os->idx != HP_PC_HEAP_IDX) {
                uint32_t w = os->idx >> 6;
                uint64_t bit = 1ULL << (os->idx & 63u);
                uint64_t lo = c->ref_lo[w];
                c->pin_bits[w] |= bit;
                c->ref_hi[w] |= (lo & bit);
                c->ref_lo[w] = lo | bit;
            }
            return &os->page;
        }
    }

    if (createFlag == 0) return NULL;

    /* Cache miss: allocate free slot or evict cold unpinned victim via CLOCK */
    uint32_t idx = HP_PC_HEAP_IDX;
    if (c->n_used < c->cache_limit) {
        idx = hp_pc_alloc_free_slot(c);
    } else {
        idx = hp_pc_clock_evict(c);
        if (idx == HP_PC_HEAP_IDX) {
            if (createFlag == 1) return NULL; /* Let SQLite spill dirty pages cleanly */
            if (c->n_used < c->max_slots) {
                idx = hp_pc_alloc_free_slot(c);
            }
        }
    }

    if (__builtin_expect(idx != HP_PC_HEAP_IDX, 1)) {
        HpPcSlot *s = hp_pc_slot(c, idx);
        s->key = key;
        *(void **)s->page.pExtra = NULL;
        if (!hp_pc_map_insert(c, key, s)) {
            uint32_t w = idx >> 6;
            uint64_t bit = 1ULL << (idx & 63u);
            c->free_bits[w] |= bit;
            if (w < c->free_hint) c->free_hint = w;
            c->n_used--;
            return NULL;
        }
        /* Insert referenced at 01: newly inserted pages survive at least one full
         * clock sweep before eviction, while re-referenced hot pages promote to 11. */
        uint32_t w = idx >> 6;
        uint64_t bit = 1ULL << (idx & 63u);
        c->pin_bits[w] |= bit;
        c->ref_lo[w] |= bit;
        c->ref_hi[w] &= ~bit;
        return &s->page;
    }

    /* Emergency createFlag == 2 heap overflow slot when 100% of slab is pinned */
    size_t total_sz = c->hdr_off + sizeof(HpPcSlot);
    unsigned char *mem = (unsigned char *)malloc(total_sz);
    if (!mem) return NULL;
    HpPcSlot *hs = (HpPcSlot *)(mem + c->hdr_off);
    hs->page.pBuf = mem;
    hs->page.pExtra = mem + c->sz_page;
    *(void **)hs->page.pExtra = NULL;
    hs->key = key;
    hs->idx = HP_PC_HEAP_IDX;
    if (!hp_pc_map_insert(c, key, hs)) {
        free(mem);
        return NULL;
    }
    c->ovf_heap_used++;
    return &hs->page;
}

static void hp_pc2_unpin(sqlite3_pcache *p, sqlite3_pcache_page *pPg, int discard) {
    HpPcache *c = (HpPcache *)p;
    if (__builtin_expect(c->magic == HP_PC_MAGIC_FALLBACK, 0)) {
        hp_pc_default_methods.xUnpin(((HpPcacheFallback *)p)->inner, pPg, discard);
        return;
    }
    HpPcSlot *s = (HpPcSlot *)pPg;
    uint32_t idx = s->idx;
    if (__builtin_expect(idx == HP_PC_HEAP_IDX, 0)) {
        hp_pc_map_remove(c, s->key);
        c->ovf_heap_used--;
        free(s->page.pBuf);
        return;
    }
    uint32_t w = idx >> 6;
    uint64_t bit = 1ULL << (idx & 63u);
    c->pin_bits[w] &= ~bit;
    if (__builtin_expect(discard || c->n_used > c->cache_limit, 0)) {
        hp_pc_release_slab_slot(c, s);
    }
}

static void hp_pc2_rekey(sqlite3_pcache *p, sqlite3_pcache_page *pPg,
                         unsigned oldKey, unsigned newKey) {
    HpPcache *c = (HpPcache *)p;
    if (__builtin_expect(c->magic == HP_PC_MAGIC_FALLBACK, 0)) {
        unsigned t = hp_pc_temp_key;
        if (t != 0u && (newKey == t || oldKey == t)) {
            unsigned ok = (oldKey == t) ? 0u : oldKey;
            unsigned nk = (newKey == t) ? 0u : newKey;
            hp_pc_default_methods.xRekey(((HpPcacheFallback *)p)->inner, pPg, ok, nk);
        } else {
            hp_pc_default_methods.xRekey(((HpPcacheFallback *)p)->inner, pPg, oldKey, newKey);
        }
        return;
    }
    if (oldKey == newKey) return;
    HpPcSlot *s = (HpPcSlot *)pPg;
    hp_pc_map_remove(c, oldKey);
    s->key = newKey;
    (void)hp_pc_map_insert(c, newKey, s);
}

static void hp_pc2_truncate(sqlite3_pcache *p, unsigned iLimit) {
    HpPcache *c = (HpPcache *)p;
    if (__builtin_expect(c->magic == HP_PC_MAGIC_FALLBACK, 0)) {
        hp_pc_default_methods.xTruncate(((HpPcacheFallback *)p)->inner, iLimit);
        return;
    }
    if (c->temp_lock_slot != HP_PC_DIRECT_EMPTY && HP_PC_LOCK_KEY >= iLimit) {
        HpPcSlot *ls = hp_pc_slot(c, c->temp_lock_slot);
        c->temp_lock_slot = HP_PC_DIRECT_EMPTY;
        uint32_t w = ls->idx >> 6;
        uint64_t bit = 1ULL << (ls->idx & 63u);
        c->pin_bits[w] &= ~bit;
        c->ref_lo[w] &= ~bit;
        c->ref_hi[w] &= ~bit;
        c->free_bits[w] |= bit;
        if (w < c->free_hint) c->free_hint = w;
        c->n_used--;
    }
    if (iLimit == 0u) {
        if (c->direct && c->max_key < c->direct_cap) {
            memset(c->direct, 0xFF, (size_t)(c->max_key + 1u) * sizeof(uint16_t));
        } else if (c->direct) {
            memset(c->direct, 0xFF, (size_t)c->direct_cap * sizeof(uint16_t));
        }
        if (c->ovf && c->ovf_used > 0u) {
            for (uint32_t i = 0; i < c->ovf_cap; i++) {
                if (c->ovf[i].state == 1u && c->ovf[i].slot &&
                    c->ovf[i].slot->idx == HP_PC_HEAP_IDX) {
                    free(c->ovf[i].slot->page.pBuf);
                }
            }
            memset(c->ovf, 0, (size_t)c->ovf_cap * sizeof(HpPcOvfEntry));
            c->ovf_used = 0;
            c->ovf_tomb = 0;
        }
        c->ovf_heap_used = 0;
        memset(c->pin_bits, 0, (size_t)c->n_words * sizeof(uint64_t));
        memset(c->ref_lo, 0, (size_t)c->n_words * sizeof(uint64_t));
        memset(c->ref_hi, 0, (size_t)c->n_words * sizeof(uint64_t));
        memset(c->free_bits, 0xFF, (size_t)c->n_words * sizeof(uint64_t));
        uint32_t rem = c->max_slots & 63u;
        if (rem != 0u) {
            uint64_t valid_mask = (1ULL << rem) - 1ULL;
            c->free_bits[c->n_words - 1u] = valid_mask;
            c->pin_bits[c->n_words - 1u] = ~valid_mask;
        }
        c->n_used = 0;
        c->max_key = 0;
        c->clock_word = 0;
        c->free_hint = 0;
        return;
    }
    if (iLimit > c->max_key && c->ovf_used == 0u) return;
    if (c->direct && iLimit < c->direct_cap) {
        uint32_t end = (c->max_key < c->direct_cap) ? c->max_key : (c->direct_cap - 1u);
        for (uint32_t k = iLimit; k <= end; k++) {
            uint16_t idx = c->direct[k];
            if (idx < HP_PC_DIRECT_OVF) {
                HpPcSlot *s = hp_pc_slot(c, idx);
                c->direct[k] = HP_PC_DIRECT_EMPTY;
                uint32_t w = (uint32_t)idx >> 6;
                uint64_t bit = 1ULL << (idx & 63u);
                c->pin_bits[w] &= ~bit;
                c->ref_lo[w] &= ~bit;
                c->ref_hi[w] &= ~bit;
                c->free_bits[w] |= bit;
                if (w < c->free_hint) c->free_hint = w;
                c->n_used--;
                (void)s;
            }
        }
    }
    if (c->ovf && c->ovf_used > 0u) {
        for (uint32_t i = 0; i < c->ovf_cap; i++) {
            if (c->ovf[i].state == 1u && c->ovf[i].key >= iLimit) {
                HpPcSlot *s = c->ovf[i].slot;
                uint32_t k = c->ovf[i].key;
                if (c->direct && k < c->direct_cap && c->direct[k] == HP_PC_DIRECT_OVF) {
                    c->direct[k] = HP_PC_DIRECT_EMPTY;
                }
                c->ovf[i].state = 2u;
                c->ovf[i].slot = NULL;
                c->ovf_used--;
                c->ovf_tomb++;
                if (s) {
                    if (s->idx == HP_PC_HEAP_IDX) {
                        c->ovf_heap_used--;
                        free(s->page.pBuf);
                    } else {
                        uint32_t w = s->idx >> 6;
                        uint64_t bit = 1ULL << (s->idx & 63u);
                        c->pin_bits[w] &= ~bit;
                        c->ref_lo[w] &= ~bit;
                        c->ref_hi[w] &= ~bit;
                        c->free_bits[w] |= bit;
                        if (w < c->free_hint) c->free_hint = w;
                        c->n_used--;
                    }
                }
            }
        }
    }
    if (c->max_key >= iLimit) c->max_key = iLimit - 1u;
}

static void hp_pc2_destroy(sqlite3_pcache *p) {
    HpPcache *c = (HpPcache *)p;
    if (!c) return;
    if (c->magic == HP_PC_MAGIC_FALLBACK) {
        HpPcacheFallback *fb = (HpPcacheFallback *)p;
        if (hp_pc_default_methods.xDestroy && fb->inner) {
            hp_pc_default_methods.xDestroy(fb->inner);
        }
        free(fb);
        return;
    }
    if (c->ovf && c->ovf_heap_used > 0u) {
        for (uint32_t i = 0; i < c->ovf_cap; i++) {
            if (c->ovf[i].state == 1u && c->ovf[i].slot &&
                c->ovf[i].slot->idx == HP_PC_HEAP_IDX) {
                free(c->ovf[i].slot->page.pBuf);
            }
        }
    }
    free(c->pin_bits);
    free(c->ref_lo);
    free(c->ref_hi);
    free(c->free_bits);
    free(c->direct);
    free(c->ovf);
    if (c->is_thp_slab) {
        __atomic_store_n(&hp_pc_thp_in_use, 0, __ATOMIC_RELEASE);
    } else {
        free(c->slab);
    }
    free(c);
}

static void hp_pc2_shrink(sqlite3_pcache *p) {
    HpPcache *c = (HpPcache *)p;
    if (c->magic == HP_PC_MAGIC_FALLBACK) {
        if (hp_pc_default_methods.xShrink) {
            hp_pc_default_methods.xShrink(((HpPcacheFallback *)p)->inner);
        }
        return;
    }
    for (uint32_t w = 0; w < c->n_words; w++) {
        uint64_t unpinned = ~(c->pin_bits[w] | c->free_bits[w]);
        while (unpinned != 0ULL) {
            uint32_t b = (uint32_t)__builtin_ctzll(unpinned);
            unpinned &= (unpinned - 1ULL);
            uint32_t idx = (w << 6) | b;
            hp_pc_release_slab_slot(c, hp_pc_slot(c, idx));
        }
    }
}

static void hp_pcache_rekey_cb(sqlite3_pcache *p, sqlite3_pcache_page *pg,
                               unsigned old_key, unsigned new_key) {
    unsigned t = hp_pc_temp_key;
    if (t != 0u && (new_key == t || old_key == t)) {
        unsigned ok = (old_key == t) ? 0u : old_key;
        unsigned nk = (new_key == t) ? 0u : new_key;
        hp_pc_base_rekey(p, pg, ok, nk);
    } else {
        hp_pc_base_rekey(p, pg, old_key, new_key);
    }
}

#if !defined(_WIN32)
static void *hp_mmap_anon_aligned_2m(size_t map_sz) {
    if (map_sz == 0) return NULL;
    const size_t align = 2u * 1024u * 1024u;
    void *raw = mmap(NULL, map_sz + align, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (raw == MAP_FAILED) return NULL;
    uintptr_t raw_u = (uintptr_t)raw;
    uintptr_t aligned_u = (raw_u + (align - 1u)) & ~(align - 1u);
    size_t head_trim = (size_t)(aligned_u - raw_u);
    size_t tail_trim = align - head_trim;
    if (head_trim > 0) (void)munmap(raw, head_trim);
    unsigned char *ptr = (unsigned char *)aligned_u;
    if (tail_trim > 0) (void)munmap(ptr + map_sz, tail_trim);
    (void)madvise(ptr, map_sz, MADV_HUGEPAGE);
    for (size_t off = 0; off < map_sz; off += 4096u) {
        ((volatile unsigned char *)ptr)[off] = 0;
    }
    (void)madvise(ptr, map_sz, MADV_COLLAPSE);
    return ptr;
}
#endif

static bool hp_sqlite_configure_cache_impl(int64_t n_slots) {
    if (hp_sqlite_initialized) return false;
    if (hp_sqlite_cache_configured) return true;
    const char *cust_env = getenv("HPHP_CUSTOM_PCACHE2");
    int want_custom = !(cust_env && cust_env[0] == '0' && cust_env[1] == '\0');
    int hdrsz = 0;
    (void)sqlite3_config(SQLITE_CONFIG_PCACHE_HDRSZ, &hdrsz);
    size_t slot_sz = 4416u; /* 69 * 64 B, coprime to 64 L1d sets */
    size_t min_slot = 4096u + (hdrsz > 0 ? (size_t)hdrsz : 0u) + sizeof(HpPcSlot);
    if (min_slot > slot_sz) {
        slot_sz = ((min_slot + 63u) & ~(size_t)63u) | 64u;
    }

#if !defined(_WIN32)
    void *arena = NULL;
    if (n_slots > 0) {
        size_t arena_sz = (size_t)n_slots * slot_sz;
        const size_t align = 2u * 1024u * 1024u;
        size_t map_sz = (arena_sz + align - 1u) & ~(align - 1u);
        arena = hp_mmap_anon_aligned_2m(map_sz);
    }
#else
    void *arena = NULL;
    (void)n_slots;
#endif

    if (want_custom && arena != NULL && n_slots > 0 && n_slots <= 65530 &&
        sqlite3_config(SQLITE_CONFIG_GETPCACHE2, &hp_pc_default_methods) == SQLITE_OK) {
        hp_pc_thp_slab = (unsigned char *)arena;
        hp_pc_thp_slot_stride = slot_sz;
        hp_pc_thp_slots = (uint32_t)n_slots;
        hp_pc_thp_in_use = 0;
        hp_pc_custom_enabled = 1;
        hp_pc_base_rekey = hp_pc_default_methods.xRekey;
        memset(&hp_pc_methods, 0, sizeof(hp_pc_methods));
        hp_pc_methods.iVersion   = 1;
        hp_pc_methods.pArg       = NULL;
        hp_pc_methods.xInit      = hp_pc2_init;
        hp_pc_methods.xShutdown  = hp_pc2_shutdown;
        hp_pc_methods.xCreate    = hp_pc2_create;
        hp_pc_methods.xCachesize = hp_pc2_cachesize;
        hp_pc_methods.xPagecount = hp_pc2_pagecount;
        hp_pc_methods.xFetch     = hp_pc2_fetch;
        hp_pc_methods.xUnpin     = hp_pc2_unpin;
        hp_pc_methods.xRekey     = hp_pc2_rekey;
        hp_pc_methods.xTruncate  = hp_pc2_truncate;
        hp_pc_methods.xDestroy   = hp_pc2_destroy;
        hp_pc_methods.xShrink    = hp_pc2_shrink;
        if (sqlite3_config(SQLITE_CONFIG_PCACHE2, &hp_pc_methods) == SQLITE_OK) {
            hp_sqlite_cache_configured = 1;
            return true;
        }
        hp_pc_custom_enabled = 0;
        hp_pc_thp_slab = NULL;
    }

    /* Fallback path (HPHP_CUSTOM_PCACHE2=0 or no THP slab): stock pcache1 + xRekey */
    if (arena != NULL && n_slots > 0) {
        (void)sqlite3_config(SQLITE_CONFIG_PAGECACHE, arena, (int)slot_sz, (int)n_slots);
    }
    const char *rk = getenv("HPHP_SQLITE_PCACHE_REKEY");
    if (!(rk && rk[0] == '0' && rk[1] == '\0')) {
        if (sqlite3_config(SQLITE_CONFIG_GETPCACHE2, &hp_pc_methods) == SQLITE_OK &&
            hp_pc_methods.xRekey) {
            hp_pc_base_rekey = hp_pc_methods.xRekey;
            hp_pc_methods.xRekey = hp_pcache_rekey_cb;
            (void)sqlite3_config(SQLITE_CONFIG_PCACHE2, &hp_pc_methods);
        }
    }
    hp_sqlite_cache_configured = 1;
    return true;
}

static bool hp_sqlite_ensure_init(void) {
    if (hp_sqlite_initialized) return true;
    if (!hp_sqlite_cache_configured) {
        int64_t slots = 0;
        const char *se = getenv("HPHP_SQLITE_PCACHE_SLOTS");
        if (se && *se) {
            long v = strtol(se, NULL, 10);
            if (v > 0 && v <= 1048576) slots = (int64_t)v;
        } else {
            const char *te = getenv("HPHP_SQLITE_THP_CACHE");
            if (te && te[0] == '1' && te[1] == '\0') {
                slots = 11872; /* exact 25 * 2 MiB = 50.00 MiB at 4,416 B/slot */
            }
        }
        (void)hp_sqlite_configure_cache_impl(slots);
    }
    if (sqlite3_initialize() != SQLITE_OK) return false;
    hp_sqlite_initialized = 1;
    return true;
}

static void hp_pcache_maybe_enable_4k(sqlite3 *db) {
    if (!db || !hp_pc_base_rekey || hp_pc_temp_key != 0u) return;
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db, "PRAGMA page_size", -1, &st, NULL) == SQLITE_OK && st) {
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int64(st, 0) == 4096) {
            hp_pc_temp_key = (0x40000000u / 4096u) + 1u; /* 262145 */
        }
        sqlite3_finalize(st);
    }
}

/* Persistent O_RDONLY fd for the opened DB file (never closed while any
 * connection is open so POSIX fcntl locks on the inode are never dropped). */
#if !defined(_WIN32)
static sqlite3 *hp_db_ro_owner = NULL;
static int hp_db_ro_fd = -1;
static char hp_db_ro_path[512];

static int hp_open_rdonly_cloexec(const char *path) {
    if (!path || !*path || path[0] == ':') return -1;
    return open(path, O_RDONLY | O_CLOEXEC);
}

static void hp_db_ro_track(sqlite3 *db, const char *path) {
    if (!db || !path || !*path || path[0] == ':') return;
    if (hp_db_ro_owner == NULL && hp_db_ro_fd < 0) {
        int fd = hp_open_rdonly_cloexec(path);
        if (fd >= 0) {
            hp_db_ro_fd = fd;
            hp_db_ro_owner = db;
            snprintf(hp_db_ro_path, sizeof hp_db_ro_path, "%s", path);
        }
    }
}

static void hp_db_ro_release_after_close(sqlite3 *db) {
    if (db && hp_db_ro_owner == db) {
        if (hp_db_ro_fd >= 0) {
            close(hp_db_ro_fd);
            hp_db_ro_fd = -1;
        }
        hp_db_ro_owner = NULL;
        hp_db_ro_path[0] = '\0';
    }
}
#endif

/* ---- generic B-tree cursor binding ---- */
#if defined(__GNUC__)
#define HP_BT_WEAK __attribute__((weak))
#else
#define HP_BT_WEAK
#endif
HP_BT_WEAK unsigned int hp_bt_root_impl(sqlite3 *db, const char *z, int i);
HP_BT_WEAK void *hp_bt_open_impl(sqlite3 *db, const char *z, int isidx);
HP_BT_WEAK void hp_bt_close_impl(void *v);
HP_BT_WEAK int hp_bt_first_impl(void *v);
HP_BT_WEAK int hp_bt_last_impl(void *v);
HP_BT_WEAK int hp_bt_next_impl(void *v);
HP_BT_WEAK int hp_bt_prev_impl(void *v);
HP_BT_WEAK int hp_bt_seek_impl(void *v, int64_t r);
HP_BT_WEAK int hp_bt_seek_slot_impl(void *v, int slot, int64_t r);
HP_BT_WEAK int hp_bt_fetch_slot_impl(void *v, int slot, int64_t r, int64_t *out_ptr, int64_t *out_len);
HP_BT_WEAK int hp_bt_fetch_sorted_impl(void *v, int64_t r, int64_t *out_ptr, int64_t *out_len);
HP_BT_WEAK int64_t hp_bt_rowid_impl(void *v);
HP_BT_WEAK const unsigned char *hp_bt_payload_impl(void *v, int *pn);
HP_BT_WEAK int hp_bt_payload_size_impl(void *v);
HP_BT_WEAK void *hp_bt_payload_pin_impl(void *v);
HP_BT_WEAK void hp_bt_page_release_impl(void *v);
HP_BT_WEAK int hp_bt_count_key_impl(void *v, int64_t key);
HP_BT_WEAK int hp_bt_count_range_impl(void *v, int64_t lo, int64_t hi, int64_t *out, int64_t cap);
HP_BT_WEAK void *hp_bt_multi_seek_impl(void *v, const int64_t *keys, int n);
HP_BT_WEAK int hp_bt_multi_seek_slots_impl(void *v, const int64_t *keys, const int64_t *slots, int n, int64_t *hits_out, int64_t hits_cap);
HP_BT_WEAK void *hp_bt_tail_impl(void *v, int n);
HP_BT_WEAK int hp_bt_tail_into_impl(void *v, int n, int64_t *keys_out, int64_t keys_cap, int64_t *hits_out, int64_t hits_cap);
HP_BT_WEAK int hp_bt_multi_payloads_impl(void *v, int64_t *out, int64_t cap);
HP_BT_WEAK int hp_bt_multi_keys_impl(void *v, int64_t *out, int64_t cap);
HP_BT_WEAK void hp_bt_multi_release_impl(void *v);

static void *bt_h(hval v) { return (void *)(intptr_t)hp_val_to_int(v); }

hval hpbi_bt_root(hval dbv, hval name, hval isidx) {
    sqlite3 *db = hp_sqlite_db(dbv);
    hstr *s = hp_val_to_str(name);
    return hp_of_int(hp_bt_root_impl ? (int64_t)hp_bt_root_impl(db, s->data, (int)hp_val_to_int(isidx)) : 0);
}
hval hpbi_bt_open(hval dbv, hval name, hval isidx) {
    sqlite3 *db = hp_sqlite_db(dbv);
    hstr *s;
    if (!hp_bt_open_impl) return hp_of_int(0);
    s = hp_val_to_str(name);
    return hp_of_int((int64_t)(intptr_t)hp_bt_open_impl(db, s->data, (int)hp_val_to_int(isidx)));
}
hval hpbi_bt_open_safe(hval dbv, hval name, hval isidx) {
    if (dbv.tag != HV_INT || dbv.u.i == 0 || name.tag != HV_STR || !name.u.s)
        return hp_of_int(0);
    return hpbi_bt_open(dbv, name, isidx);
}
hval hpbi_bt_close(hval h) { if (hp_bt_close_impl) hp_bt_close_impl(bt_h(h)); return hp_of_bool(true); }
hval hpbi_bt_first(hval h) { return hp_of_int(hp_bt_first_impl ? hp_bt_first_impl(bt_h(h)) : -1); }
hval hpbi_bt_last(hval h) { return hp_of_int(hp_bt_last_impl ? hp_bt_last_impl(bt_h(h)) : -1); }
hval hpbi_bt_next(hval h) { return hp_of_int(hp_bt_next_impl ? hp_bt_next_impl(bt_h(h)) : 0); }
hval hpbi_bt_prev(hval h) { return hp_of_int(hp_bt_prev_impl ? hp_bt_prev_impl(bt_h(h)) : 0); }
hval hpbi_bt_seek(hval h, hval rowid) { return hp_of_int(hp_bt_seek_impl ? hp_bt_seek_impl(bt_h(h), (int64_t)hp_val_to_int(rowid)) : -1); }
hval hpbi_bt_seek_slot(hval h, hval slot, hval rowid) {
    if (!hp_bt_seek_slot_impl) return hp_of_int(-1);
    return hp_of_int(hp_bt_seek_slot_impl(bt_h(h), (int)hp_val_to_int(slot), (int64_t)hp_val_to_int(rowid)));
}
hval hpbi_bt_fetch_slot(hval h, hval slot, hval rowid, hval out) {
    hp_iarr_t *a = iarr_of(out);
    if (!hp_bt_fetch_slot_impl || !a || !a->leased || a->cap < 2) return hp_of_int(-1);
    return hp_of_int(hp_bt_fetch_slot_impl(bt_h(h), (int)hp_val_to_int(slot),
                                           (int64_t)hp_val_to_int(rowid), &a->v[0], &a->v[1]));
}
hval hpbi_bt_fetch_sorted(hval h, hval rowid, hval out) {
    hp_iarr_t *a = iarr_of(out);
    if (!hp_bt_fetch_sorted_impl || !a || !a->leased || a->cap < 2) return hp_of_int(-1);
    return hp_of_int(hp_bt_fetch_sorted_impl(bt_h(h), (int64_t)hp_val_to_int(rowid), &a->v[0], &a->v[1]));
}
hval hpbi_bt_rowid(hval h) { return hp_of_int(hp_bt_rowid_impl ? hp_bt_rowid_impl(bt_h(h)) : -1); }
hval hpbi_bt_payload_ptr(hval h) {
    int n = 0;
    const unsigned char *p;
    if (!hp_bt_payload_impl) return hp_of_int(0);
    p = hp_bt_payload_impl(bt_h(h), &n);
    return hp_of_int((int64_t)(intptr_t)p);
}
hval hpbi_bt_payload_size(hval h) {
    return hp_of_int(hp_bt_payload_size_impl ? hp_bt_payload_size_impl(bt_h(h)) : 0);
}
hval hpbi_bt_payload_pin(hval h) {
    return hp_of_int((int64_t)(intptr_t)(hp_bt_payload_pin_impl ? hp_bt_payload_pin_impl(bt_h(h)) : 0));
}
hval hpbi_bt_page_release(hval pin) {
    if (hp_bt_page_release_impl)
        hp_bt_page_release_impl((void *)(intptr_t)hp_val_to_int(pin));
    return hp_of_bool(true);
}

/* ---- record decoder ---- */
static _Thread_local struct { int off, len, st; } g_bt_col[16];
static _Thread_local int g_bt_ncol;
static _Thread_local const unsigned char *g_bt_base;

static int64_t hp_bt_varint(const unsigned char *p, int *used) {
    unsigned char c = p[0];
    if (!(c & 0x80)) { *used = 1; return (int64_t)c; }
    uint64_t v = (uint64_t)(c & 0x7f);
    for (int i = 1; i < 8; i++) {
        c = p[i];
        v = (v << 7) | (uint64_t)(c & 0x7f);
        if (!(c & 0x80)) { *used = i + 1; return (int64_t)v; }
    }
    *used = 9;
    return (int64_t)((v << 8) | p[8]);
}

static int64_t hp_bt_varint_n(const unsigned char *p, int n, int *used) {
    *used = 0;
    if (!p || n < 1) return -1;
    unsigned char c = p[0];
    if (!(c & 0x80)) { *used = 1; return (int64_t)c; }
    uint64_t v = (uint64_t)(c & 0x7f);
    for (int i = 1; i < 8 && i < n; i++) {
        c = p[i];
        v = (v << 7) | (uint64_t)(c & 0x7f);
        if (!(c & 0x80)) { *used = i + 1; return (int64_t)v; }
    }
    if (n >= 9) { *used = 9; return (int64_t)((v << 8) | p[8]); }
    return -1;
}

static int hp_bt_st_len(int64_t st) {
    if (st == 0 || st == 8 || st == 9) return 0;
    if (st >= 1 && st <= 4) return (int)st;
    if (st == 5) return 6;
    if (st == 6 || st == 7) return 8;
    if (st >= 12) return (int)((st - 12) / 2);
    return 0;
}

static int64_t hp_bt_decode_cols(const unsigned char *p, int n) {
    g_bt_ncol = 0;
    if (!p || n < 1) return -1;
    int used = 0;
    int64_t hdr = hp_bt_varint(p, &used);
    if (hdr < 1 || hdr > n) return -1;
    int k = used;
    int off = (int)hdr;
    int nc = 0;
    while (k < (int)hdr && nc < 16) {
        int u2 = 0;
        int64_t st = hp_bt_varint(p + k, &u2);
        k += u2;
        int len = hp_bt_st_len(st);
        g_bt_col[nc].st = (int)st;
        g_bt_col[nc].off = off;
        g_bt_col[nc].len = len;
        off += len;
        nc++;
    }
    g_bt_base = p;
    g_bt_ncol = nc;
    return nc;
}

int64_t hp_bt_cols_t(int64_t h) {
    int n = 0;
    const unsigned char *p = hp_bt_payload_impl
        ? hp_bt_payload_impl((void *)(intptr_t)h, &n) : NULL;
    return hp_bt_decode_cols(p, n);
}
int64_t hp_bt_col_off_t(int64_t i) { return (i >= 0 && i < g_bt_ncol) ? g_bt_col[i].off : 0; }
int64_t hp_bt_col_len_t(int64_t i) { return (i >= 0 && i < g_bt_ncol) ? g_bt_col[i].len : 0; }

static int64_t hp_bt_col_int_value(int64_t i) {
    if (i < 0 || i >= g_bt_ncol) return 0;
    int st = g_bt_col[i].st;
    int off = g_bt_col[i].off;
    int len = g_bt_col[i].len;
    if (st == 8) return 0;
    if (st == 9) return 1;
    if (len <= 0 || len > 8) return 0;
    const unsigned char *q = g_bt_base + off;
    uint64_t v = 0;
    for (int j = 0; j < len; j++) v = (v << 8) | q[j];
    if (len < 8 && (q[0] & 0x80)) v |= ~0ULL << (len * 8);
    return (int64_t)v;
}
int64_t hp_bt_col_int_t(int64_t i) { return hp_bt_col_int_value(i); }

int64_t hp_bt_col_int_at_t(int64_t h, int64_t col) {
    if (col < 0 || col >= 16 || !hp_bt_payload_impl) return 0;
    int n = 0;
    const unsigned char *p = hp_bt_payload_impl((void *)(intptr_t)h, &n);
    if (!p || n < 1) return 0;
    int used = 0;
    int64_t hdr = hp_bt_varint_n(p, n, &used);
    if (used <= 0 || hdr < used || hdr > n) return 0;
    int k = used;
    int64_t off = hdr;
    for (int64_t i = 0; i <= col; i++) {
        if (k >= hdr) return 0;
        int nst = 0;
        int64_t st = hp_bt_varint_n(p + k, (int)hdr - k, &nst);
        if (nst <= 0 || k + nst > hdr) return 0;
        k += nst;
        int len = hp_bt_st_len(st);
        if (len < 0 || off + len > n) return 0;
        if (i == col) {
            if (st == 8) return 0;
            if (st == 9) return 1;
            if (len <= 0 || len > 8) return 0;
            const unsigned char *q = p + off;
            uint64_t v = 0;
            for (int j = 0; j < len; j++) v = (v << 8) | q[j];
            if (len < 8 && (q[0] & 0x80)) v |= ~0ULL << (len * 8);
            return (int64_t)v;
        }
        off += len;
    }
    return 0;
}

static inline __attribute__((always_inline)) int64_t
hp_bt_read_payload_raw(const unsigned char *restrict p, int n, int64_t *restrict out, int64_t cap) {
    if (__builtin_expect(!p || !out || cap < 0 || n < 1, 0)) return -1;
    int k;
    int64_t hdr;
    unsigned char c0 = p[0];
    if (__builtin_expect(!(c0 & 0x80), 1)) {
        hdr = (int64_t)c0;
        k = 1;
    } else {
        hdr = hp_bt_varint_n(p, n, &k);
    }
    if (__builtin_expect(k <= 0 || hdr < k || hdr > n, 0)) return -1;
    int ihdr = (int)hdr;
    size_t un = (size_t)n;
    size_t off = (size_t)ihdr;
    int64_t *o = out;
    int64_t *o_end = out + cap * 4;
    while (k < ihdr && o < o_end) {
        uint64_t st;
        unsigned char s0 = p[k];
        if (__builtin_expect(!(s0 & 0x80), 1)) {
            st = (uint64_t)s0;
            k++;
        } else if (__builtin_expect(k + 1 < ihdr && !(p[k + 1] & 0x80), 1)) {
            st = ((uint64_t)(s0 & 0x7f) << 7) | (uint64_t)p[k + 1];
            k += 2;
        } else {
            int u2 = 0;
            st = (uint64_t)hp_bt_varint_n(p + k, ihdr - k, &u2);
            if (__builtin_expect(u2 <= 0 || k + u2 > ihdr, 0)) return -1;
            k += u2;
        }
        /* Hottest cases first: TEXT/BLOB (st >= 12) and NULL/ROWID (st == 0). */
        if (__builtin_expect(st >= 12ULL, 1)) {
            uint64_t ulen = (st - 12ULL) >> 1;
            if (__builtin_expect(ulen > (uint64_t)(un - off), 0)) return -1;
            o[0] = (int64_t)st;
            o[1] = (int64_t)off;
            o[2] = (int64_t)ulen;
            o[3] = 0;
            off += (size_t)ulen;
            o += 4;
            continue;
        }
        if (__builtin_expect(st == 0ULL, 1)) {
            o[0] = 0;
            o[1] = (int64_t)off;
            o[2] = 0;
            o[3] = 0;
            o += 4;
            continue;
        }
        size_t len;
        int64_t value = 0;
        switch ((unsigned)st) {
            case 2: {
                len = 2;
                if (__builtin_expect(un - off < 2, 0)) return -1;
                uint16_t raw;
                memcpy(&raw, p + off, 2);
                value = (int64_t)(int16_t)__builtin_bswap16(raw);
                break;
            }
            case 3: {
                len = 3;
                if (__builtin_expect(un - off < 3, 0)) return -1;
                uint16_t hi16;
                memcpy(&hi16, p + off, 2);
                uint32_t v = ((uint32_t)__builtin_bswap16(hi16) << 8) | (uint32_t)p[off + 2];
                if (v & 0x800000u) v |= 0xFF000000u;
                value = (int64_t)(int32_t)v;
                break;
            }
            case 1: {
                len = 1;
                if (__builtin_expect(un - off < 1, 0)) return -1;
                value = (int64_t)(int8_t)p[off];
                break;
            }
            case 4: {
                len = 4;
                if (__builtin_expect(un - off < 4, 0)) return -1;
                uint32_t raw;
                memcpy(&raw, p + off, 4);
                value = (int64_t)(int32_t)__builtin_bswap32(raw);
                break;
            }
            case 8:
                len = 0;
                break;
            case 9:
                len = 0;
                value = 1;
                break;
            case 5: {
                len = 6;
                if (__builtin_expect(un - off < 6, 0)) return -1;
                uint32_t hi32;
                uint16_t lo16;
                memcpy(&hi32, p + off, 4);
                memcpy(&lo16, p + off + 4, 2);
                uint64_t v = ((uint64_t)__builtin_bswap32(hi32) << 16) |
                             (uint64_t)__builtin_bswap16(lo16);
                if (v & (1ULL << 47)) v |= 0xFFFF000000000000ULL;
                value = (int64_t)v;
                break;
            }
            case 6: {
                len = 8;
                if (__builtin_expect(un - off < 8, 0)) return -1;
                uint64_t raw;
                memcpy(&raw, p + off, 8);
                value = (int64_t)__builtin_bswap64(raw);
                break;
            }
            case 7:
                len = 8;
                if (__builtin_expect(un - off < 8, 0)) return -1;
                break;
            default:
                return -1;
        }
        o[0] = (int64_t)st;
        o[1] = (int64_t)off;
        o[2] = (int64_t)len;
        o[3] = value;
        off += len;
        o += 4;
    }
    return (o - out) >> 2;
}
static int64_t hp_bt_read_raw(int64_t h, int64_t *out, int64_t cap) {
    int n = 0;
    const unsigned char *p = hp_bt_payload_impl
        ? hp_bt_payload_impl((void *)(intptr_t)h, &n) : NULL;
    return hp_bt_read_payload_raw(p, n, out, cap);
}

hval hpbi_bt_cols(hval h) { return hp_of_int(hp_bt_cols_t((int64_t)hp_val_to_int(h))); }
hval hpbi_bt_col_off(hval i) { return hp_of_int(hp_bt_col_off_t((int64_t)hp_val_to_int(i))); }
hval hpbi_bt_col_len(hval i) { return hp_of_int(hp_bt_col_len_t((int64_t)hp_val_to_int(i))); }
hval hpbi_bt_col_int(hval i) { return hp_of_int(hp_bt_col_int_t((int64_t)hp_val_to_int(i))); }
hval hpbi_bt_col_int_at(hval h, hval col) {
    return hp_of_int(hp_bt_col_int_at_t((int64_t)hp_val_to_int(h), (int64_t)hp_val_to_int(col)));
}
hval hpbi_bt_count_key(hval h, hval key) {
    if (!hp_bt_count_key_impl) return hp_of_int(-1);
    return hp_of_int((int64_t)hp_bt_count_key_impl(bt_h(h), (int64_t)hp_val_to_int(key)));
}
hval hpbi_bt_count_range(hval h, hval lo, hval hi, hval out) {
    hp_iarr_t *a = iarr_of(out);
    if (!hp_bt_count_range_impl || !a) return hp_of_int(-1);
    return hp_of_int((int64_t)hp_bt_count_range_impl(
        bt_h(h), hp_val_to_int(lo), hp_val_to_int(hi), a->v, a->cap));
}
hval hpbi_bt_multi_seek(hval h, hval keys, hval count) {
    hp_iarr_t *a = iarr_of(keys);
    int64_t n = hp_val_to_int(count);
    if (!hp_bt_multi_seek_impl || !a || !a->leased || n < 1 || n > a->cap)
        return hp_of_int(0);
    return hp_of_int((int64_t)(intptr_t)hp_bt_multi_seek_impl(bt_h(h), a->v, (int)n));
}
hval hpbi_bt_multi_seek_slots(hval h, hval keys, hval slots, hval count, hval hits) {
    hp_iarr_t *ak = iarr_of(keys);
    hp_iarr_t *as = iarr_of(slots);
    hp_iarr_t *ao = iarr_of(hits);
    int64_t n = hp_val_to_int(count);
    if (!hp_bt_multi_seek_slots_impl || !ak || !as || !ao ||
        !ak->leased || !as->leased || !ao->leased || n < 1 || n > ak->cap || n > as->cap)
        return hp_of_bool(false);
    return hp_of_bool(hp_bt_multi_seek_slots_impl(bt_h(h), ak->v, as->v, (int)n, ao->v, ao->cap) != 0);
}
hval hpbi_bt_tail(hval h, hval count) {
    int64_t n = hp_val_to_int(count);
    if (!hp_bt_tail_impl || n < 1 || n > 64) return hp_of_int(0);
    return hp_of_int((int64_t)(intptr_t)hp_bt_tail_impl(bt_h(h), (int)n));
}
hval hpbi_bt_tail_into(hval h, hval count, hval keys, hval hits) {
    hp_iarr_t *ak = iarr_of(keys);
    hp_iarr_t *ao = iarr_of(hits);
    int64_t n = hp_val_to_int(count);
    if (!hp_bt_tail_into_impl || !ak || !ao || !ak->leased || !ao->leased || n < 1 || n > 64)
        return hp_of_int(-1);
    return hp_of_int((int64_t)hp_bt_tail_into_impl(bt_h(h), (int)n, ak->v, ak->cap, ao->v, ao->cap));
}
hval hpbi_bt_multi_payloads(hval result, hval out) {
    hp_iarr_t *a = iarr_of(out);
    if (!hp_bt_multi_payloads_impl || !a || !a->leased) return hp_of_bool(false);
    return hp_of_bool(hp_bt_multi_payloads_impl(
        (void *)(intptr_t)hp_val_to_int(result), a->v, a->cap) != 0);
}
hval hpbi_bt_multi_keys(hval result, hval out) {
    hp_iarr_t *a = iarr_of(out);
    if (!hp_bt_multi_keys_impl || !a || !a->leased) return hp_of_int(-1);
    return hp_of_int(hp_bt_multi_keys_impl(
        (void *)(intptr_t)hp_val_to_int(result), a->v, a->cap));
}
hval hpbi_bt_multi_release(hval result) {
    if (hp_bt_multi_release_impl)
        hp_bt_multi_release_impl((void *)(intptr_t)hp_val_to_int(result));
    return hp_of_bool(true);
}
hval hpbi_bt_read(hval h, hval out, hval cols) {
    hp_iarr_t *a = iarr_of(out);
    int64_t c = hp_val_to_int(cols);
    if (!a || c < 0 || c > a->cap / 4) return hp_of_int(-1);
    return hp_of_int(hp_bt_read_raw(hp_val_to_int(h), a->v, c));
}
int64_t hp_bt_read_t(int64_t h, int64_t out, int64_t cols) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)out;
    if (!a || cols < 0 || cols > a->cap / 4) return -1;
    return hp_bt_read_raw(h, a->v, cols);
}
/* General-purpose raw SQLite binary record decoder: parses (ptr, len) directly
 * into out[c*4 + {serial_type, byte_off, byte_len, int_val}], returning column count or -1. */
int64_t hp_bt_record_parse_t(int64_t ptr, int64_t len, int64_t out, int64_t max_cols) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)out;
    if (__builtin_expect(!ptr || len < 1 || len > 0x7fffffffLL || !a || !a->leased ||
                         max_cols < 1 || max_cols > a->cap / 4, 0)) return -1;
    return hp_bt_read_payload_raw((const unsigned char *)(intptr_t)ptr, (int)len, a->v, max_cols);
}
hval hpbi_bt_record_parse(hval ptr, hval len, hval out, hval max_cols) {
    hp_iarr_t *a = iarr_of(out);
    int64_t p = hp_val_to_int(ptr);
    int64_t n = hp_val_to_int(len);
    int64_t c = hp_val_to_int(max_cols);
    if (!p || n < 1 || n > 0x7fffffffLL || !a || !a->leased || c < 1 || c > a->cap / 4)
        return hp_of_int(-1);
    return hp_of_int(hp_bt_read_payload_raw((const unsigned char *)(intptr_t)p, (int)n, a->v, c));
}
/* General-purpose batched SQLite binary record decoder over a stride-3 {found, ptr, len}
 * hits iarr (from bt_tail_into / bt_multi_seek_slots): decodes count rows into out
 * at stride cols_per_row * 4 ints/row. Returns count on success or -1 on malformed record. */
int64_t hp_bt_records_parse_batch_t(int64_t hits, int64_t count, int64_t out, int64_t cols_per_row) {
    hp_iarr_t *ah = (hp_iarr_t *)(intptr_t)hits;
    hp_iarr_t *ao = (hp_iarr_t *)(intptr_t)out;
    if (__builtin_expect(!ah || !ao || !ah->leased || !ao->leased ||
                         count < 0 || cols_per_row < 1 || cols_per_row > 64 ||
                         count * 3 > ah->cap || count * cols_per_row * 4 > ao->cap, 0))
        return -1;
    int64_t stride = cols_per_row * 4;
    const int64_t *hv = ah->v;
    int64_t *dst = ao->v;
    for (int64_t r = 0; r < count; r++, hv += 3, dst += stride) {
        if (__builtin_expect(hv[0] == 0, 0)) {
            memset(dst, 0, (size_t)stride * sizeof(int64_t));
            continue;
        }
        int64_t p = hv[1];
        int64_t n = hv[2];
        if (__builtin_expect(!p || n < 1 || n > 0x7fffffffLL, 0)) return -1;
        int64_t nc = hp_bt_read_payload_raw((const unsigned char *)(intptr_t)p, (int)n, dst, cols_per_row);
        if (__builtin_expect(nc < 0, 0)) return -1;
        if (__builtin_expect(nc < cols_per_row, 0)) {
            memset(dst + nc * 4, 0, (size_t)((cols_per_row - nc) * 4) * sizeof(int64_t));
        }
    }
    return count;
}
hval hpbi_bt_records_parse_batch(hval hits, hval count, hval out, hval cols_per_row) {
    hp_iarr_t *ah = iarr_of(hits);
    hp_iarr_t *ao = iarr_of(out);
    if (!ah || !ao) return hp_of_int(-1);
    return hp_of_int(hp_bt_records_parse_batch_t(
        (int64_t)(intptr_t)ah, hp_val_to_int(count),
        (int64_t)(intptr_t)ao, hp_val_to_int(cols_per_row)));
}

/* General-purpose descending monotonicity check over a parsed batch of SQLite
 * binary records (hits: stride-3 {found, ptr, len}; cols: stride ints/row from
 * bt_records_parse_batch). Validates text serial type (st >= 13 && (st & 1) == 1)
 * and payload bounds for column col_idx across 0..count-1, then checks non-increasing
 * lexicographical order (cur <= prev). Returns: 1 = monotonic descending,
 * 0 = out-of-order, -1 = invalid bounds/type/unfound row. */
int64_t hp_bt_records_check_mono_t(int64_t hits, int64_t cols, int64_t count,
                                   int64_t col_idx, int64_t stride) {
    hp_iarr_t *ah = (hp_iarr_t *)(intptr_t)hits;
    hp_iarr_t *ac = (hp_iarr_t *)(intptr_t)cols;
    if (__builtin_expect(!ah || !ac || !ah->leased || !ac->leased ||
                         count < 0 || col_idx < 0 || stride < 4 ||
                         col_idx > (stride - 4) / 4 ||
                         count > ah->cap / 3 || count > ac->cap / stride, 0))
        return -1;
    const int64_t *hv = ah->v;
    const int64_t *cv = ac->v + col_idx * 4;
    const unsigned char *prev = NULL;
    int64_t prev_len = 0;
    for (int64_t i = 0; i < count; i++, hv += 3, cv += stride) {
        if (__builtin_expect(hv[0] == 0 || hv[1] == 0 || hv[2] < 0, 0)) return -1;
        int64_t st = cv[0];
        if (__builtin_expect(st < 13 || (st & 1) == 0, 0)) return -1;
        int64_t hit_len = hv[2];
        int64_t off = cv[1];
        int64_t len = cv[2];
        if (__builtin_expect(off < 0 || len < 0 || off > hit_len || len > hit_len - off, 0))
            return -1;
        const unsigned char *cur = (const unsigned char *)(intptr_t)hv[1] + off;
        if (__builtin_expect(i > 0, 1)) {
            size_t min_len = (size_t)(len < prev_len ? len : prev_len);
            int cmp = min_len ? memcmp(cur, prev, min_len) : 0;
            if (__builtin_expect(cmp > 0 || (cmp == 0 && len > prev_len), 0)) return 0;
        }
        prev = cur;
        prev_len = len;
    }
    return 1;
}
hval hpbi_bt_records_check_mono(hval hits, hval cols, hval count, hval col_idx, hval stride) {
    hp_iarr_t *ah = iarr_of(hits);
    hp_iarr_t *ac = iarr_of(cols);
    if (!ah || !ac) return hp_of_int(-1);
    return hp_of_int(hp_bt_records_check_mono_t(
        (int64_t)(intptr_t)ah, (int64_t)(intptr_t)ac,
        hp_val_to_int(count), hp_val_to_int(col_idx), hp_val_to_int(stride)));
}

/* Startup parity check for table-tail scan safety:
 * Compares SELECT id, <col> FROM <table> ORDER BY <col> DESC, id DESC LIMIT <limit>
 * against  SELECT id, <col> FROM <table> ORDER BY id DESC LIMIT <limit>.
 * Returns: "" on mismatch/error, "EMPTY" if 0 rows, else top row's <col> string. */
static bool hp_is_sql_ident(const char *s, size_t n) {
    if (!s || n == 0 || n > 64) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '_')) return false;
    }
    return true;
}

hstr *hp_bt_check_tail_parity_t(int64_t dbv, hstr *table, hstr *col, int64_t limit) {
    sqlite3 *db = (sqlite3 *)(intptr_t)dbv;
    if (!db || !table || !col || limit < 1 || limit > 1000) return hp_str_lit("");
    if (!hp_is_sql_ident(table->data, table->len) || !hp_is_sql_ident(col->data, col->len))
        return hp_str_lit("");
    char q1[256], q2[256];
    snprintf(q1, sizeof q1, "SELECT id, %s FROM %s ORDER BY %s DESC, id DESC LIMIT %lld",
             col->data, table->data, col->data, (long long)limit);
    snprintf(q2, sizeof q2, "SELECT id, %s FROM %s ORDER BY id DESC LIMIT %lld",
             col->data, table->data, (long long)limit);
    sqlite3_stmt *s1 = NULL, *s2 = NULL;
    if (sqlite3_prepare_v2(db, q1, -1, &s1, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(db, q2, -1, &s2, NULL) != SQLITE_OK) {
        if (s1) sqlite3_finalize(s1);
        if (s2) sqlite3_finalize(s2);
        return hp_str_lit("");
    }
    bool ok = true, saw_any = false;
    char top_val[128];
    size_t top_len = 0;
    for (;;) {
        int r1 = sqlite3_step(s1);
        int r2 = sqlite3_step(s2);
        if (r1 != r2) { ok = false; break; }
        if (r1 == SQLITE_DONE) break;
        if (r1 != SQLITE_ROW) { ok = false; break; }
        if (sqlite3_column_int64(s1, 0) != sqlite3_column_int64(s2, 0)) {
            ok = false; break;
        }
        if (!saw_any) {
            const unsigned char *t = sqlite3_column_text(s1, 1);
            int tl = sqlite3_column_bytes(s1, 1);
            if (!t || tl <= 0 || tl >= (int)sizeof(top_val)) { ok = false; break; }
            memcpy(top_val, t, (size_t)tl);
            top_len = (size_t)tl;
            saw_any = true;
        }
    }
    sqlite3_finalize(s1);
    sqlite3_finalize(s2);
    if (!ok) return hp_str_lit("");
    if (!saw_any) return hp_str_lit("EMPTY");
    return hp_str_new(top_val, top_len);
}

hval hpbi_bt_check_tail_parity(hval dbv, hval tablev, hval colv, hval limitv) {
    return hp_of_str(hp_bt_check_tail_parity_t(
        hp_val_to_int(dbv), hp_val_to_str(tablev),
        hp_val_to_str(colv), hp_val_to_int(limitv)));
}

/* ==== WAL-coalescing VFS (main conn) + Streaming Checkpoint VFS (ckpt conn) ==== */
#if !defined(_WIN32)
#define HP_WAL_BUF_CAP    0x1FFFFu /* 131,071 B: single pwrite64 ceiling (~31 WAL frames) */
#define HP_CK_VFS_BUF_CAP 126976u  /* 31 * 4096 B (<= 0x1FFFF) ascending DB write coalesce */
#define HP_CK_SLICE_BYTES 1048576  /* 1 MiB (256 pages) writeback slice */
#define HP_CK_SLICE_GAP   2097152  /* split slice on offset gap > 2 MiB */

typedef struct {
    sqlite3_file base;
    sqlite3_file *real;
    unsigned char *buf;
    size_t n, cap;
    sqlite3_int64 off, next;
    int wal, commit_hdr;
} HpWalFile;

static sqlite3_vfs *hp_wal_base_vfs;
static sqlite3_vfs hp_wal_vfs;
static char hp_wal_vfs_name[96];

static int hp_wal_flush(HpWalFile *f) {
    if (!f->n) return SQLITE_OK;
    int rc = SQLITE_OK;
    for (size_t at = 0; at < f->n && rc == SQLITE_OK; at += HP_WAL_BUF_CAP) {
        size_t n = f->n - at;
        if (n > HP_WAL_BUF_CAP) n = HP_WAL_BUF_CAP;
        rc = f->real->pMethods->xWrite(f->real, f->buf + at, (int)n,
                                       f->off + (sqlite3_int64)at);
    }
    f->n = 0;
    return rc;
}
#define HP_WAL_FLUSH(f) do { int hp_rc_ = hp_wal_flush((HpWalFile *)(f)); if (hp_rc_ != SQLITE_OK) return hp_rc_; } while (0)

static int hp_wal_close(sqlite3_file *file) {
    HpWalFile *f = (HpWalFile *)file;
    int rc = hp_wal_flush(f);
    if (f->buf) { free(f->buf); f->buf = NULL; }
    int rc2 = f->real->pMethods->xClose(f->real);
    return rc != SQLITE_OK ? rc : rc2;
}
static int hp_wal_read(sqlite3_file *file, void *buf, int n, sqlite3_int64 off) {
    HP_WAL_FLUSH(file);
    HpWalFile *f = (HpWalFile *)file;
    return f->real->pMethods->xRead(f->real, buf, n, off);
}
static int hp_wal_write(sqlite3_file *file, const void *buf, int n, sqlite3_int64 off) {
    HpWalFile *f = (HpWalFile *)file;
    if (!f->wal || n <= 0) return f->real->pMethods->xWrite(f->real, buf, n, off);
    /* Rewritten frame header after cache spill: flush & pass through immediately. */
    if (n == 24 && off != f->next) {
        HP_WAL_FLUSH(file);
        f->next = off + n;
        const unsigned char *h = (const unsigned char *)buf;
        f->commit_hdr = (h[4] | h[5] | h[6] | h[7]) != 0;
        return f->real->pMethods->xWrite(f->real, buf, n, off);
    }
    f->next = off + n;
    if ((size_t)n > HP_WAL_BUF_CAP || !f->buf) {
        HP_WAL_FLUSH(file);
        f->commit_hdr = 0;
        return f->real->pMethods->xWrite(f->real, buf, n, off);
    }
    /* Reserve 4,120 B when a 24B frame header arrives so header+page never split! */
    size_t need_room = (n == 24) ? 4120u : (size_t)n;
    if (f->n && (off != f->off + (sqlite3_int64)f->n || f->n + need_room > f->cap)) {
        HP_WAL_FLUSH(file);
    }
    if (!f->n) f->off = off;
    memcpy(f->buf + f->n, buf, (size_t)n);
    f->n += (size_t)n;
    if (n == 24) {
        const unsigned char *h = (const unsigned char *)buf;
        f->commit_hdr = (h[4] | h[5] | h[6] | h[7]) != 0;
        return SQLITE_OK;
    }
    if (f->commit_hdr) {
        f->commit_hdr = 0;
        return hp_wal_flush(f);
    }
    return SQLITE_OK;
}
static int hp_wal_truncate(sqlite3_file *file, sqlite3_int64 size) {
    HpWalFile *f = (HpWalFile *)file;
    f->commit_hdr = 0;
    HP_WAL_FLUSH(file);
    return f->real->pMethods->xTruncate(f->real, size);
}
static int hp_wal_sync(sqlite3_file *file, int flags) {
    HpWalFile *f = (HpWalFile *)file;
    f->commit_hdr = 0;
    HP_WAL_FLUSH(file);
    return f->real->pMethods->xSync(f->real, flags);
}
static int hp_wal_size(sqlite3_file *file, sqlite3_int64 *size) {
    HP_WAL_FLUSH(file);
    HpWalFile *f = (HpWalFile *)file;
    return f->real->pMethods->xFileSize(f->real, size);
}
static int hp_wal_lock(sqlite3_file *file, int level) {
    return ((HpWalFile *)file)->real->pMethods->xLock(((HpWalFile *)file)->real, level);
}
static int hp_wal_unlock(sqlite3_file *file, int level) {
    HP_WAL_FLUSH(file);
    return ((HpWalFile *)file)->real->pMethods->xUnlock(((HpWalFile *)file)->real, level);
}
static int hp_wal_reserved(sqlite3_file *file, int *result) {
    return ((HpWalFile *)file)->real->pMethods->xCheckReservedLock(((HpWalFile *)file)->real, result);
}
static int hp_wal_control(sqlite3_file *file, int op, void *arg) {
    HP_WAL_FLUSH(file);
    return ((HpWalFile *)file)->real->pMethods->xFileControl(((HpWalFile *)file)->real, op, arg);
}
static int hp_wal_sector(sqlite3_file *file) {
    return ((HpWalFile *)file)->real->pMethods->xSectorSize(((HpWalFile *)file)->real);
}
static int hp_wal_device(sqlite3_file *file) {
    return ((HpWalFile *)file)->real->pMethods->xDeviceCharacteristics(((HpWalFile *)file)->real);
}
static int hp_wal_shm_map(sqlite3_file *file, int page, int size, int extend, void volatile **out) {
    return ((HpWalFile *)file)->real->pMethods->xShmMap(((HpWalFile *)file)->real, page, size, extend, out);
}
static int hp_wal_shm_lock(sqlite3_file *file, int off, int n, int flags) {
    return ((HpWalFile *)file)->real->pMethods->xShmLock(((HpWalFile *)file)->real, off, n, flags);
}
static void hp_wal_shm_barrier(sqlite3_file *file) {
    ((HpWalFile *)file)->real->pMethods->xShmBarrier(((HpWalFile *)file)->real);
}
static int hp_wal_shm_unmap(sqlite3_file *file, int del) {
    return ((HpWalFile *)file)->real->pMethods->xShmUnmap(((HpWalFile *)file)->real, del);
}
static int hp_wal_fetch(sqlite3_file *file, sqlite3_int64 off, int n, void **out) {
    HpWalFile *f = (HpWalFile *)file;
    if (f->real->pMethods->iVersion < 3 || !f->real->pMethods->xFetch) { *out = NULL; return SQLITE_OK; }
    return f->real->pMethods->xFetch(f->real, off, n, out);
}
static int hp_wal_unfetch(sqlite3_file *file, sqlite3_int64 off, void *ptr) {
    HpWalFile *f = (HpWalFile *)file;
    if (f->real->pMethods->iVersion < 3 || !f->real->pMethods->xUnfetch) return SQLITE_OK;
    return f->real->pMethods->xUnfetch(f->real, off, ptr);
}
static const sqlite3_io_methods hp_wal_io = {
    3, hp_wal_close, hp_wal_read, hp_wal_write, hp_wal_truncate, hp_wal_sync,
    hp_wal_size, hp_wal_lock, hp_wal_unlock, hp_wal_reserved, hp_wal_control,
    hp_wal_sector, hp_wal_device, hp_wal_shm_map, hp_wal_shm_lock,
    hp_wal_shm_barrier, hp_wal_shm_unmap, hp_wal_fetch, hp_wal_unfetch
};
static int hp_wal_open(sqlite3_vfs *vfs, const char *name, sqlite3_file *file,
                       int flags, int *out_flags) {
    (void)vfs;
    HpWalFile *f = (HpWalFile *)file;
    memset(f, 0, sizeof(*f));
    f->real = (sqlite3_file *)(f + 1);
    int rc = hp_wal_base_vfs->xOpen(hp_wal_base_vfs, name, f->real, flags, out_flags);
    f->wal = (flags & SQLITE_OPEN_WAL) != 0;
    if (rc == SQLITE_OK && f->wal) {
        f->buf = (unsigned char *)malloc(HP_WAL_BUF_CAP);
        if (f->buf) f->cap = HP_WAL_BUF_CAP;
    }
    f->base.pMethods = (rc == SQLITE_OK && f->real->pMethods) ? &hp_wal_io : NULL;
    return rc;
}
static const char *hp_wal_vfs_register(const char *base) {
    if (hp_wal_base_vfs) return hp_wal_vfs_name;
    sqlite3_vfs *b = sqlite3_vfs_find(base);
    if (!b) return NULL;
    hp_wal_base_vfs = b;
    snprintf(hp_wal_vfs_name, sizeof hp_wal_vfs_name, "hphp-wal-coalesce-%s", b->zName);
    hp_wal_vfs = *b;
    hp_wal_vfs.zName = hp_wal_vfs_name;
    hp_wal_vfs.szOsFile = (int)sizeof(HpWalFile) + b->szOsFile;
    hp_wal_vfs.xOpen = hp_wal_open;
    hp_wal_vfs.pNext = NULL;
    if (sqlite3_vfs_register(&hp_wal_vfs, 0) != SQLITE_OK) { hp_wal_base_vfs = NULL; return NULL; }
    return hp_wal_vfs_name;
}

/* ---- Background PASSIVE checkpoint worker + Streaming Checkpoint VFS ---- */
typedef struct {
    sqlite3 *main_db;
    sqlite3 *ckpt_db;
    pthread_t thread;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int state;                 /* 0 idle, 1 bulk req, 2 bulk run, 3 tail req, 4 tail run,
                                * 5 needs hold, 6 stop, 7 forced, 8 restart pending,
                                * 9 maint req (WAL writeback + DB/WAL fadvise), 10 maint run */
    int maint_return_state;
    int pending_bulk;
    int active_flag;           /* 1 only while a checkpoint/hold is actively running */
    int hold_flag;             /* 1 ONLY when writes are held near hold_frames (lock-free!) */
    int worker_busy;           /* 1 while worker is executing bulk/tail/maint pass */
    int need_read_release;     /* one-shot pulse to release carried-over read tx once */
    int stats_enabled;
    int started;
    int threshold_frames;
    uint32_t wal_frames;
    uint32_t copied_mark;      /* latest backfilled frame count (for uncopied delta!) */
    uint32_t hold_frames;      /* only hold writes for rewind once WAL >= hold_frames (0=off) */
    uint64_t wal_generation;
    uint32_t force_frames;     /* sync fallback threshold (0=disabled!) */
    uint32_t boost_frames;     /* adaptive nice boost when uncopied >= boost_frames (0=off) */
    int base_nice;             /* default 19 (1.4% CFS share -> zero event-loop p99 stalls) */
    int boost_nice;            /* default 10 (only engaged if uncopied >= boost_frames) */
    int max_hold_ms;
    int64_t hold_since_ms;
    int64_t hold_cooldown_until_ms;
    int restart_wait;
    uint32_t restart_frames;
    uint64_t restarts;
    /* 2 GB memory-wall eviction state (strictly on $SQLITE_PATH and -wal!) */
    int db_ro_fd;              /* persistent O_RDONLY fd on main DB (owned by hp_db_ro_fd or self) */
    int db_ro_fd_owned;
    int wal_ro_fd;             /* persistent O_RDONLY fd on <path>-wal */
    char wal_path[520];
    int walkick_frames;        /* ~512 frames = 2 MiB stride */
    int64_t walkick_bytes;     /* 2 MiB stride */
    int64_t db_drop_ms;        /* periodic read-side feed.db fadvise(DONTNEED) stride (default 2000ms) */
    int64_t last_db_drop_ms;
    uint32_t tick_div;
    uint32_t wb_frames;        /* worker-published WAL frames handed to sync_file_range */
    int64_t wb_off;            /* worker-side WAL byte offset handed to sync_file_range */
    int64_t wal_dropped_off;   /* worker-side 4096-aligned WAL offset evicted via DONTNEED */
    int worker_copied;         /* worker-side last backfilled frame count */
    uint64_t ckpt_slices_evicted;
    uint64_t wal_bytes_evicted;
    uint64_t db_drops;
} HpSqliteCkpt;

static HpSqliteCkpt hp_sqlite_ckpt = {
    .mu = PTHREAD_MUTEX_INITIALIZER,
    .cv = PTHREAD_COND_INITIALIZER,
    .db_ro_fd = -1,
    .wal_ro_fd = -1
};

static void hp_ckpt_worker_walkick(HpSqliteCkpt *w, int64_t min_delta) {
    uint32_t live = __atomic_load_n(&w->wal_frames, __ATOMIC_ACQUIRE);
    if (live == 0 || min_delta <= 0) return;
    if (w->wal_ro_fd < 0 && w->wal_path[0]) {
        w->wal_ro_fd = hp_open_rdonly_cloexec(w->wal_path);
    }
    int fd = w->wal_ro_fd;
    if (fd < 0) return;
    int64_t wal_end = 32 + (int64_t)live * 4120;
    if (wal_end < w->wb_off) {
        /* WAL rewound: reset watermarks cleanly */
        w->wb_off = 0;
        w->wal_dropped_off = 0;
        w->worker_copied = 0;
        __atomic_store_n(&w->wb_frames, 0u, __ATOMIC_RELEASE);
    }
    if (wal_end - w->wb_off >= min_delta) {
        (void)sync_file_range(fd, (off_t)w->wb_off, (off_t)(wal_end - w->wb_off),
                              SYNC_FILE_RANGE_WRITE);
        w->wb_off = wal_end;
        __atomic_store_n(&w->wb_frames, live, __ATOMIC_RELEASE);
    }
}

static void hp_ckpt_drop_copied_wal(HpSqliteCkpt *w, int ndone) {
    if (ndone <= 0) return;
    if (w->wal_ro_fd < 0 && w->wal_path[0]) {
        w->wal_ro_fd = hp_open_rdonly_cloexec(w->wal_path);
    }
    int fd = w->wal_ro_fd;
    if (fd < 0) return;
    if (ndone < w->worker_copied) {
        w->wal_dropped_off = 0;
        w->wb_off = 0;
        __atomic_store_n(&w->wb_frames, 0u, __ATOMIC_RELEASE);
    }
    w->worker_copied = ndone;
    int64_t copied_bytes = 32 + (int64_t)ndone * 4120;
    int64_t drop_end = copied_bytes & ~(int64_t)4095;
    if (drop_end > w->wal_dropped_off) {
        if (drop_end > w->wb_off) {
            (void)sync_file_range(fd, (off_t)w->wb_off,
                                  (off_t)(drop_end - w->wb_off),
                                  SYNC_FILE_RANGE_WRITE);
            w->wb_off = drop_end;
            __atomic_store_n(&w->wb_frames, (uint32_t)ndone, __ATOMIC_RELEASE);
        }
        int64_t span = drop_end - w->wal_dropped_off;
        (void)sync_file_range(fd, (off_t)w->wal_dropped_off, (off_t)span,
                              SYNC_FILE_RANGE_WAIT_BEFORE);
        (void)posix_fadvise(fd, (off_t)w->wal_dropped_off, (off_t)span,
                            POSIX_FADV_DONTNEED);
        w->wal_dropped_off = drop_end;
        w->wal_bytes_evicted += (uint64_t)span;
    }
}

/* Streaming Checkpoint VFS ("hphp-ckpt-*") used exclusively by the background
 * checkpoint connection:
 *   - 124 KiB (31 * 4 KiB <= 0x1FFFF) ascending DB write coalescing
 *   - 3-stage 1 MiB gap-split (> 2 MiB) slice pipeline:
 *       s[0] -> SYNC_FILE_RANGE_WRITE
 *       s[2] -> SYNC_FILE_RANGE_WAIT_BEFORE + POSIX_FADV_DONTNEED (on persistent O_RDONLY DB fd)
 *   - Mid-checkpoint WAL async writeback kick on every 1 MiB slice roll */
typedef struct {
    sqlite3_file base;
    sqlite3_file *real;
    unsigned char *buf;
    size_t n;
    sqlite3_int64 off;
    int is_main_db;
    int in_ckpt;
    int vfs_err;
    int64_t s_lo[3], s_hi[3], s_cnt[3];
} HpCkFile;

static sqlite3_vfs *hp_ck_base_vfs;
static sqlite3_vfs hp_ck_vfs;
static char hp_ck_vfs_name[96];

static void hp_ck_clear_slices(HpCkFile *f) {
    for (int i = 0; i < 3; i++) { f->s_lo[i] = 0; f->s_hi[i] = 0; f->s_cnt[i] = 0; }
}

static void hp_ck_evict_range(int64_t lo, int64_t hi, int64_t written_bytes) {
    int fd = hp_sqlite_ckpt.db_ro_fd;
    if (fd < 0 || hi <= lo) return;
    int64_t p_lo = lo & ~(int64_t)4095;
    int64_t p_hi = (hi + 4095) & ~(int64_t)4095;
    int64_t span = p_hi - p_lo;
    if (span <= 0) return;
    (void)sync_file_range(fd, (off_t)p_lo, (off_t)span, SYNC_FILE_RANGE_WAIT_BEFORE);
    if (written_bytes > 0 && span <= 2 * written_bytes) {
        (void)posix_fadvise(fd, (off_t)p_lo, (off_t)span, POSIX_FADV_DONTNEED);
        hp_sqlite_ckpt.ckpt_slices_evicted++;
    }
}

static void hp_ck_roll_slice(HpCkFile *f) {
    if (f->s_cnt[0] <= 0) return;
    if (f->s_cnt[2] > 0) {
        hp_ck_evict_range(f->s_lo[2], f->s_hi[2], f->s_cnt[2]);
    }
    int fd = hp_sqlite_ckpt.db_ro_fd;
    if (fd >= 0 && f->s_hi[0] > f->s_lo[0]) {
        int64_t p_lo = f->s_lo[0] & ~(int64_t)4095;
        int64_t p_hi = (f->s_hi[0] + 4095) & ~(int64_t)4095;
        if (p_hi > p_lo) {
            (void)sync_file_range(fd, (off_t)p_lo, (off_t)(p_hi - p_lo), SYNC_FILE_RANGE_WRITE);
        }
    }
    f->s_lo[2] = f->s_lo[1]; f->s_hi[2] = f->s_hi[1]; f->s_cnt[2] = f->s_cnt[1];
    f->s_lo[1] = f->s_lo[0]; f->s_hi[1] = f->s_hi[0]; f->s_cnt[1] = f->s_cnt[0];
    f->s_lo[0] = 0; f->s_hi[0] = 0; f->s_cnt[0] = 0;
    if (hp_sqlite_ckpt.walkick_bytes > 0) {
        hp_ckpt_worker_walkick(&hp_sqlite_ckpt, hp_sqlite_ckpt.walkick_bytes);
    }
}

static void hp_ck_record_written(HpCkFile *f, int64_t off, int64_t len) {
    if (!f->in_ckpt || len <= 0) return;
    if (f->s_cnt[0] > 0) {
        if (off < f->s_lo[0] || (off - f->s_hi[0]) > HP_CK_SLICE_GAP) {
            hp_ck_roll_slice(f);
        }
    }
    if (f->s_cnt[0] == 0) {
        f->s_lo[0] = off;
        f->s_hi[0] = off + len;
        f->s_cnt[0] = len;
    } else {
        if (off + len > f->s_hi[0]) f->s_hi[0] = off + len;
        f->s_cnt[0] += len;
    }
    if (f->s_cnt[0] >= HP_CK_SLICE_BYTES) {
        hp_ck_roll_slice(f);
    }
}

static int hp_ck_flush(HpCkFile *f) {
    if (!f->n) return SQLITE_OK;
    size_t len = f->n;
    sqlite3_int64 off = f->off;
    f->n = 0;
    int rc = f->real->pMethods->xWrite(f->real, f->buf, (int)len, off);
    if (rc == SQLITE_OK) {
        hp_ck_record_written(f, (int64_t)off, (int64_t)len);
    } else if (f->vfs_err == SQLITE_OK) {
        f->vfs_err = rc;
    }
    return rc;
}

static int hp_ck_close(sqlite3_file *file) {
    HpCkFile *f = (HpCkFile *)file;
    int frc = hp_ck_flush(f);
    f->in_ckpt = 0;
    hp_ck_clear_slices(f);
    if (f->buf) { free(f->buf); f->buf = NULL; }
    int crc = f->real->pMethods->xClose(f->real);
    return frc != SQLITE_OK ? frc : crc;
}
static int hp_ck_read(sqlite3_file *file, void *buf, int n, sqlite3_int64 off) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->n) { int frc = hp_ck_flush(f); if (frc != SQLITE_OK) return frc; }
    return f->real->pMethods->xRead(f->real, buf, n, off);
}
static int hp_ck_write(sqlite3_file *file, const void *buf, int n, sqlite3_int64 off) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->is_main_db && f->in_ckpt && n > 0 && (size_t)n <= HP_CK_VFS_BUF_CAP && f->buf) {
        if (f->n && (off != f->off + (sqlite3_int64)f->n || f->n + (size_t)n > HP_CK_VFS_BUF_CAP)) {
            int frc = hp_ck_flush(f);
            if (frc != SQLITE_OK) return frc;
        }
        if (!f->n) f->off = off;
        memcpy(f->buf + f->n, buf, (size_t)n);
        f->n += (size_t)n;
        if (f->n >= HP_CK_VFS_BUF_CAP) return hp_ck_flush(f);
        return SQLITE_OK;
    }
    if (f->n) { int frc = hp_ck_flush(f); if (frc != SQLITE_OK) return frc; }
    int rc = f->real->pMethods->xWrite(f->real, buf, n, off);
    if (rc == SQLITE_OK && f->is_main_db && f->in_ckpt) {
        hp_ck_record_written(f, (int64_t)off, (int64_t)n);
    } else if (rc != SQLITE_OK && f->vfs_err == SQLITE_OK) {
        f->vfs_err = rc;
    }
    return rc;
}
static int hp_ck_truncate(sqlite3_file *file, sqlite3_int64 size) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->n) { int frc = hp_ck_flush(f); if (frc != SQLITE_OK) return frc; }
    if (f->vfs_err != SQLITE_OK) return f->vfs_err;
    return f->real->pMethods->xTruncate(f->real, size);
}
static int hp_ck_sync(sqlite3_file *file, int flags) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->n) { int frc = hp_ck_flush(f); if (frc != SQLITE_OK) return frc; }
    if (f->vfs_err != SQLITE_OK) return f->vfs_err;
    return f->real->pMethods->xSync(f->real, flags);
}
static int hp_ck_size(sqlite3_file *file, sqlite3_int64 *size) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->n) { int frc = hp_ck_flush(f); if (frc != SQLITE_OK) return frc; }
    return f->real->pMethods->xFileSize(f->real, size);
}
static int hp_ck_lock(sqlite3_file *file, int level) {
    return ((HpCkFile *)file)->real->pMethods->xLock(((HpCkFile *)file)->real, level);
}
static int hp_ck_unlock(sqlite3_file *file, int level) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->n) { int frc = hp_ck_flush(f); if (frc != SQLITE_OK) return frc; }
    return f->real->pMethods->xUnlock(f->real, level);
}
static int hp_ck_reserved(sqlite3_file *file, int *result) {
    return ((HpCkFile *)file)->real->pMethods->xCheckReservedLock(((HpCkFile *)file)->real, result);
}
static int hp_ck_control(sqlite3_file *file, int op, void *arg) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->is_main_db && op == SQLITE_FCNTL_CKPT_START) {
        f->vfs_err = SQLITE_OK;
        f->n = 0;
        hp_ck_clear_slices(f);
        f->in_ckpt = 1;
    } else if (f->is_main_db && op == SQLITE_FCNTL_CKPT_DONE) {
        int frc = f->n ? hp_ck_flush(f) : SQLITE_OK;
        f->in_ckpt = 0;
        if (frc == SQLITE_OK && f->vfs_err == SQLITE_OK) {
            int fd = hp_sqlite_ckpt.db_ro_fd;
            if (f->s_cnt[0] > 0 && fd >= 0 && f->s_hi[0] > f->s_lo[0]) {
                int64_t p_lo = f->s_lo[0] & ~(int64_t)4095;
                int64_t p_hi = (f->s_hi[0] + 4095) & ~(int64_t)4095;
                if (p_hi > p_lo) {
                    (void)sync_file_range(fd, (off_t)p_lo, (off_t)(p_hi - p_lo), SYNC_FILE_RANGE_WRITE);
                }
            }
            if (f->s_cnt[2] > 0) hp_ck_evict_range(f->s_lo[2], f->s_hi[2], f->s_cnt[2]);
            if (f->s_cnt[1] > 0) hp_ck_evict_range(f->s_lo[1], f->s_hi[1], f->s_cnt[1]);
            if (f->s_cnt[0] > 0) hp_ck_evict_range(f->s_lo[0], f->s_hi[0], f->s_cnt[0]);
            hp_ck_clear_slices(f);
            if (hp_sqlite_ckpt.walkick_bytes > 0) {
                hp_ckpt_worker_walkick(&hp_sqlite_ckpt, hp_sqlite_ckpt.walkick_bytes);
            }
        } else {
            hp_ck_clear_slices(f);
        }
        int brc = f->real->pMethods->xFileControl(f->real, op, arg);
        return frc != SQLITE_OK ? frc : brc;
    }
    return f->real->pMethods->xFileControl(f->real, op, arg);
}
static int hp_ck_sector(sqlite3_file *file) {
    return ((HpCkFile *)file)->real->pMethods->xSectorSize(((HpCkFile *)file)->real);
}
static int hp_ck_device(sqlite3_file *file) {
    return ((HpCkFile *)file)->real->pMethods->xDeviceCharacteristics(((HpCkFile *)file)->real);
}
static int hp_ck_shm_map(sqlite3_file *file, int page, int size, int extend, void volatile **out) {
    return ((HpCkFile *)file)->real->pMethods->xShmMap(((HpCkFile *)file)->real, page, size, extend, out);
}
static int hp_ck_shm_lock(sqlite3_file *file, int off, int n, int flags) {
    return ((HpCkFile *)file)->real->pMethods->xShmLock(((HpCkFile *)file)->real, off, n, flags);
}
static void hp_ck_shm_barrier(sqlite3_file *file) {
    ((HpCkFile *)file)->real->pMethods->xShmBarrier(((HpCkFile *)file)->real);
}
static int hp_ck_shm_unmap(sqlite3_file *file, int del) {
    return ((HpCkFile *)file)->real->pMethods->xShmUnmap(((HpCkFile *)file)->real, del);
}
static int hp_ck_fetch(sqlite3_file *file, sqlite3_int64 off, int n, void **out) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->real->pMethods->iVersion < 3 || !f->real->pMethods->xFetch) { *out = NULL; return SQLITE_OK; }
    return f->real->pMethods->xFetch(f->real, off, n, out);
}
static int hp_ck_unfetch(sqlite3_file *file, sqlite3_int64 off, void *ptr) {
    HpCkFile *f = (HpCkFile *)file;
    if (f->real->pMethods->iVersion < 3 || !f->real->pMethods->xUnfetch) return SQLITE_OK;
    return f->real->pMethods->xUnfetch(f->real, off, ptr);
}
static const sqlite3_io_methods hp_ck_io = {
    3, hp_ck_close, hp_ck_read, hp_ck_write, hp_ck_truncate, hp_ck_sync,
    hp_ck_size, hp_ck_lock, hp_ck_unlock, hp_ck_reserved, hp_ck_control,
    hp_ck_sector, hp_ck_device, hp_ck_shm_map, hp_ck_shm_lock,
    hp_ck_shm_barrier, hp_ck_shm_unmap, hp_ck_fetch, hp_ck_unfetch
};
static int hp_ck_open(sqlite3_vfs *vfs, const char *name, sqlite3_file *file,
                      int flags, int *out_flags) {
    (void)vfs;
    HpCkFile *f = (HpCkFile *)file;
    memset(f, 0, sizeof(*f));
    f->real = (sqlite3_file *)(f + 1);
    int rc = hp_ck_base_vfs->xOpen(hp_ck_base_vfs, name, f->real, flags, out_flags);
    f->is_main_db = (flags & SQLITE_OPEN_MAIN_DB) != 0;
    if (rc == SQLITE_OK && f->is_main_db) {
        f->buf = (unsigned char *)malloc(HP_CK_VFS_BUF_CAP);
    }
    f->base.pMethods = (rc == SQLITE_OK && f->real->pMethods) ? &hp_ck_io : NULL;
    return rc;
}
static const char *hp_ck_vfs_register(sqlite3_vfs *base) {
    if (!base) base = sqlite3_vfs_find(NULL);
    if (!base) return NULL;
    /* Unwrap hphp-wal-coalesce-* so both main and ckpt share the same unix-excl inode/shm */
    if (base == &hp_wal_vfs && hp_wal_base_vfs) base = hp_wal_base_vfs;
    if (hp_ck_base_vfs == base) return hp_ck_vfs_name;
    hp_ck_base_vfs = base;
    snprintf(hp_ck_vfs_name, sizeof hp_ck_vfs_name, "hphp-ckpt-%s", base->zName);
    hp_ck_vfs = *base;
    hp_ck_vfs.zName = hp_ck_vfs_name;
    hp_ck_vfs.szOsFile = (int)sizeof(HpCkFile) + base->szOsFile;
    hp_ck_vfs.xOpen = hp_ck_open;
    hp_ck_vfs.pNext = NULL;
    if (sqlite3_vfs_register(&hp_ck_vfs, 0) != SQLITE_OK) { hp_ck_base_vfs = NULL; return NULL; }
    return hp_ck_vfs_name;
}

static int64_t hp_mono_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Non-blocking kick helper: NEVER blocks the main event loop on w->mu (eliminates
 * 1-vCPU priority inversion against the nice-19 checkpoint worker). */
static void hp_ckpt_try_kick_bulk(HpSqliteCkpt *w, uint32_t nf) {
    if (pthread_mutex_trylock(&w->mu) != 0) return;
    if (w->state == 8 && nf < w->restart_frames) {
        w->restarts++;
        w->state = 0;
    }
    if (w->state == 0 || w->state == 8) {
        w->state = 1;
        __atomic_store_n(&w->worker_busy, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&w->active_flag, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&w->need_read_release, 1, __ATOMIC_RELEASE);
        pthread_cond_signal(&w->cv);
    } else if (w->state == 9 || w->state == 10) {
        w->pending_bulk = 1;
    }
    pthread_mutex_unlock(&w->mu);
}

/* Lock-free WAL commit hook: zero blocking mutex locks on the hot write path! */
static int hp_sqlite_wal_hook(void *arg, sqlite3 *db, const char *name, int nframe) {
    HpSqliteCkpt *w = (HpSqliteCkpt *)arg;
    (void)db; (void)name;
    if (nframe < 0) return SQLITE_OK;
    uint32_t nf = (uint32_t)nframe;
    __atomic_store_n(&w->wal_frames, nf, __ATOMIC_RELEASE);
    __atomic_add_fetch(&w->wal_generation, 1ULL, __ATOMIC_RELEASE);
    uint32_t cm = __atomic_load_n(&w->copied_mark, __ATOMIC_ACQUIRE);
    if (nf < cm) {
        __atomic_store_n(&w->copied_mark, 0u, __ATOMIC_RELEASE);
        cm = 0u;
    }
    if (nf > 0u) {
        uint32_t uncopied = nf - cm;
        if (uncopied >= (uint32_t)w->threshold_frames) {
            if (!__atomic_load_n(&w->worker_busy, __ATOMIC_ACQUIRE)) {
                hp_ckpt_try_kick_bulk(w, nf);
            }
        } else if (w->walkick_frames > 0 && !__atomic_load_n(&w->worker_busy, __ATOMIC_ACQUIRE)) {
            uint32_t wb = __atomic_load_n(&w->wb_frames, __ATOMIC_ACQUIRE);
            uint32_t delta = (nf >= wb) ? (nf - wb) : nf;
            if (delta >= (uint32_t)w->walkick_frames && pthread_mutex_trylock(&w->mu) == 0) {
                if (w->state == 0 || w->state == 8) {
                    w->maint_return_state = w->state;
                    w->state = 9;
                    __atomic_store_n(&w->worker_busy, 1, __ATOMIC_RELEASE);
                    pthread_cond_signal(&w->cv);
                }
                pthread_mutex_unlock(&w->mu);
            }
        }
    }
    return SQLITE_OK;
}

static void hp_ckpt_maybe_drop_db_cache(HpSqliteCkpt *w, bool force) {
    if (w->db_ro_fd < 0 || w->db_drop_ms <= 0) return;
    if (!force && __atomic_load_n(&w->copied_mark, __ATOMIC_ACQUIRE) == 0u) return;
    int64_t now = hp_mono_ms();
    int64_t last = __atomic_load_n(&w->last_db_drop_ms, __ATOMIC_ACQUIRE);
    if (force || (now - last) >= w->db_drop_ms) {
        (void)posix_fadvise(w->db_ro_fd, 0, 0, POSIX_FADV_DONTNEED);
        __atomic_store_n(&w->last_db_drop_ms, now, __ATOMIC_RELEASE);
        w->db_drops++;
    }
}

static void *hp_sqlite_ckpt_main(void *arg) {
    HpSqliteCkpt *w = (HpSqliteCkpt *)arg;
    /* Default nice=19 (1.4% CFS share during contention, 100% of idle slack ->
     * zero event-loop p99 preemption spikes on 1 vCPU!). Adaptive boost to
     * boost_nice (default 10) engages ONLY if uncopied WAL >= boost_frames. */
    id_t tid = (id_t)syscall(SYS_gettid);
    errno = 0;
    int init_nice = getpriority(PRIO_PROCESS, tid);
    int cur_nice = (errno == 0) ? init_nice : 0;
    if (setpriority(PRIO_PROCESS, tid, w->base_nice) == 0) cur_nice = w->base_nice;
    for (;;) {
        int mode, nlog = -1, ndone = -1;
        uint64_t generation;
        pthread_mutex_lock(&w->mu);
        while (w->state != 1 && w->state != 3 && w->state != 6 && w->state != 9)
            pthread_cond_wait(&w->cv, &w->mu);
        if (w->state == 6) {
            __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
            pthread_mutex_unlock(&w->mu);
            break;
        }
        mode = w->state;
        if (mode == 9) {
            w->state = 10;
            pthread_mutex_unlock(&w->mu);
            if (cur_nice != w->base_nice) {
                if (setpriority(PRIO_PROCESS, tid, w->base_nice) == 0) cur_nice = w->base_nice;
            }
            hp_ckpt_worker_walkick(w, 262144);
            if (w->worker_copied > 0) hp_ckpt_drop_copied_wal(w, w->worker_copied);
            hp_ckpt_maybe_drop_db_cache(w, false);
            pthread_mutex_lock(&w->mu);
            if (w->state == 10) {
                if (w->pending_bulk) {
                    w->pending_bulk = 0;
                    w->state = 1;
                    __atomic_store_n(&w->active_flag, 1, __ATOMIC_RELEASE);
                    __atomic_store_n(&w->need_read_release, 1, __ATOMIC_RELEASE);
                } else {
                    w->state = w->maint_return_state;
                    __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
                }
            }
            pthread_mutex_unlock(&w->mu);
            continue;
        }
        w->state = (mode == 1) ? 2 : 4;
        w->pending_bulk = 0;
        generation = __atomic_load_n(&w->wal_generation, __ATOMIC_ACQUIRE);
        pthread_mutex_unlock(&w->mu);

        /* Adaptive nice: stay at nice 19 on normal PASSIVE passes unless genuinely
         * >256 MiB behind; for brief held tail rewind passes (mode == 3, <=2048
         * frames), bump to nice 5 so rewind finishes in ~3-8 ms instead of stalling
         * writes for 100-250 ms at nice 19, then immediately drop back to nice 19. */
        {
            uint32_t live_now = __atomic_load_n(&w->wal_frames, __ATOMIC_ACQUIRE);
            uint32_t cm_now = __atomic_load_n(&w->copied_mark, __ATOMIC_ACQUIRE);
            uint32_t unc = (live_now >= cm_now) ? (live_now - cm_now) : live_now;
            int want_nice = w->base_nice;
            if (mode == 3) {
                want_nice = (w->boost_nice < 5) ? w->boost_nice : 5;
                if (want_nice > w->base_nice) want_nice = w->base_nice;
            } else if (w->boost_frames > 0u && unc >= w->boost_frames &&
                       w->boost_nice < w->base_nice) {
                want_nice = w->boost_nice;
            }
            if (want_nice != cur_nice) {
                if (setpriority(PRIO_PROCESS, tid, want_nice) == 0) cur_nice = want_nice;
            }
        }

        if (mode == 1) hp_ckpt_worker_walkick(w, 262144);

        int rc = sqlite3_wal_checkpoint_v2(w->ckpt_db, "main",
                                           SQLITE_CHECKPOINT_PASSIVE,
                                           &nlog, &ndone);
        if (rc == SQLITE_OK && ndone > 0) {
            hp_ckpt_drop_copied_wal(w, ndone);
            hp_ckpt_maybe_drop_db_cache(w, (nlog >= 0 && ndone >= nlog));
        } else {
            hp_ckpt_maybe_drop_db_cache(w, false);
        }
        if (cur_nice != w->base_nice) {
            if (setpriority(PRIO_PROCESS, tid, w->base_nice) == 0) cur_nice = w->base_nice;
        }
        if (w->stats_enabled)
            fprintf(stderr, "[sqlite-ckpt] mode=%s rc=%d log=%d done=%d restarts=%llu slices=%llu wal_evict=%lluMB db_drops=%llu\n",
                    mode == 1 ? "bulk" : "tail", rc, nlog, ndone,
                    (unsigned long long)w->restarts,
                    (unsigned long long)w->ckpt_slices_evicted,
                    (unsigned long long)(w->wal_bytes_evicted >> 20),
                    (unsigned long long)w->db_drops);
        int64_t now = hp_mono_ms();
        pthread_mutex_lock(&w->mu);
        if (rc == SQLITE_OK && ndone >= 0) {
            __atomic_store_n(&w->copied_mark, (uint32_t)ndone, __ATOMIC_RELEASE);
        }
        uint32_t live = __atomic_load_n(&w->wal_frames, __ATOMIC_ACQUIRE);
        uint64_t cur_gen = __atomic_load_n(&w->wal_generation, __ATOMIC_ACQUIRE);
        if (rc == SQLITE_OK && nlog >= 0 && ndone >= nlog && cur_gen == generation) {
            w->hold_since_ms = 0;
            __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
            __atomic_store_n(&w->active_flag, 0, __ATOMIC_RELEASE);
            __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
            /* Pulse read release ONCE so the next write commit rewinds WAL cleanly! */
            __atomic_store_n(&w->need_read_release, 1, __ATOMIC_RELEASE);
            if (w->restart_wait && nlog > 0) {
                w->state = 8;
                w->restart_frames = (uint32_t)nlog;
            } else {
                w->state = 0;
            }
        } else if (w->hold_frames > 0u && live >= w->hold_frames && now >= w->hold_cooldown_until_ms) {
            uint32_t cm_post = __atomic_load_n(&w->copied_mark, __ATOMIC_ACQUIRE);
            uint32_t unc_post = (live >= cm_post) ? (live - cm_post) : live;
            if (unc_post <= 2048u || live >= w->hold_frames * 2u) {
                /* Caught up within <=2048 tail frames: enter brief (~5 ms) write hold
                 * so mode=3 finishes cleanly and next write rewinds WAL to frame 0! */
                w->state = 5;
                __atomic_store_n(&w->hold_flag, 1, __ATOMIC_RELEASE);
                __atomic_store_n(&w->active_flag, 1, __ATOMIC_RELEASE);
                __atomic_store_n(&w->need_read_release, 1, __ATOMIC_RELEASE);
                __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
            } else {
                /* Still >2048 uncopied frames: run one non-held catch-up pass first
                 * (matching #1 FicshScript) so we never hold writes across a big pass. */
                w->hold_since_ms = 0;
                w->state = 1;
                __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
                __atomic_store_n(&w->active_flag, 1, __ATOMIC_RELEASE);
                __atomic_store_n(&w->need_read_release, 1, __ATOMIC_RELEASE);
                __atomic_store_n(&w->worker_busy, 1, __ATOMIC_RELEASE);
            }
        } else {
            /* Below hold threshold: never stall writes! Copied WAL + DB slices
             * are already evicted from OS page cache; wait for the next
             * threshold_frames of uncopied frames. */
            w->hold_since_ms = 0;
            w->state = 0;
            __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
            __atomic_store_n(&w->active_flag, 0, __ATOMIC_RELEASE);
            __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
        }
        pthread_mutex_unlock(&w->mu);
    }
    return NULL;
}

static bool hp_sqlite_ckpt_hold(void) {
    HpSqliteCkpt *w = &hp_sqlite_ckpt;
    /* Lock-free fast path: 1 atomic load, 0 syscalls, 0 mutex on 99.999% of write batches! */
    if (__builtin_expect(!__atomic_load_n(&w->hold_flag, __ATOMIC_ACQUIRE), 1)) return false;
    int64_t now = hp_mono_ms();
    bool hold = false, should_yield = false;
    pthread_mutex_lock(&w->mu);
    if (w->state == 5) {
        if (w->hold_since_ms == 0) w->hold_since_ms = now;
        if (now - w->hold_since_ms >= w->max_hold_ms) {
            w->state = 0;
            w->hold_since_ms = 0;
            w->hold_cooldown_until_ms = now + 500;
            __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
            __atomic_store_n(&w->active_flag, 0, __ATOMIC_RELEASE);
        } else {
            w->state = 3;
            __atomic_store_n(&w->worker_busy, 1, __ATOMIC_RELEASE);
            pthread_cond_signal(&w->cv);
            hold = true;
            should_yield = (now - w->hold_since_ms) >= 15;
        }
    } else if (w->state == 3 || w->state == 4) {
        hold = w->hold_since_ms != 0 && now - w->hold_since_ms < w->max_hold_ms;
        should_yield = hold && (now - w->hold_since_ms) >= 15;
    }
    pthread_mutex_unlock(&w->mu);
    if (should_yield) {
        /* Give nice-19 worker immediate CPU to finish the <=2048-frame tail
         * rewind without needing CAP_SYS_NICE (RLIMIT_NICE=0). */
        struct timespec ts = { 0, 200000L };
        (void)nanosleep(&ts, NULL);
    }
    return hold;
}

static void hp_sqlite_ckpt_stop(sqlite3 *db) {
    HpSqliteCkpt *w = &hp_sqlite_ckpt;
    if (!w->started || w->main_db != db) return;
    sqlite3_wal_hook(db, NULL, NULL);
    pthread_mutex_lock(&w->mu);
    w->state = 6;
    __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->active_flag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->need_read_release, 0, __ATOMIC_RELEASE);
    pthread_cond_signal(&w->cv);
    pthread_mutex_unlock(&w->mu);
    pthread_join(w->thread, NULL);
    sqlite3_close(w->ckpt_db);
    w->main_db = w->ckpt_db = NULL;
    w->started = 0;
    w->state = 0;
    __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->active_flag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->need_read_release, 0, __ATOMIC_RELEASE);
    w->hold_since_ms = 0;
}

static void hp_sqlite_ckpt_close_ro_fds(void) {
    HpSqliteCkpt *w = &hp_sqlite_ckpt;
    if (w->wal_ro_fd >= 0) {
        close(w->wal_ro_fd);
        w->wal_ro_fd = -1;
    }
    if (w->db_ro_fd_owned && w->db_ro_fd >= 0) {
        close(w->db_ro_fd);
    }
    w->db_ro_fd = -1;
    w->db_ro_fd_owned = 0;
    w->wal_path[0] = '\0';
}

static bool hp_sqlite_ckpt_tick(sqlite3 *db) {
    HpSqliteCkpt *w = &hp_sqlite_ckpt;
    if (!w->started || w->main_db != db) return false;

    /* Lock-free check on every pass: if wal_hook skipped a kick due to trylock
     * contention or worker just finished, kick the next bulk pass without blocking. */
    if (!__atomic_load_n(&w->worker_busy, __ATOMIC_ACQUIRE)) {
        uint32_t live = __atomic_load_n(&w->wal_frames, __ATOMIC_ACQUIRE);
        uint32_t cm = __atomic_load_n(&w->copied_mark, __ATOMIC_ACQUIRE);
        uint32_t uncopied = (live >= cm) ? (live - cm) : live;
        if (uncopied >= (uint32_t)w->threshold_frames) {
            hp_ckpt_try_kick_bulk(w, live);
        }
    }

    /* Periodic off-loop read-side feed.db fadvise(DONTNEED) (strictly after at
     * least one checkpoint has copied pages) + async WAL writeback. */
    if ((++w->tick_div & 63u) == 0u && !__atomic_load_n(&w->worker_busy, __ATOMIC_ACQUIRE)) {
        bool need_maint = false;
        if (w->db_drop_ms > 0 && w->db_ro_fd >= 0 &&
            __atomic_load_n(&w->copied_mark, __ATOMIC_ACQUIRE) > 0u) {
            int64_t now = hp_mono_ms();
            int64_t last = __atomic_load_n(&w->last_db_drop_ms, __ATOMIC_ACQUIRE);
            if ((now - last) >= w->db_drop_ms) need_maint = true;
        }
        if (!need_maint && w->walkick_frames > 0) {
            uint32_t live = __atomic_load_n(&w->wal_frames, __ATOMIC_ACQUIRE);
            uint32_t wb = __atomic_load_n(&w->wb_frames, __ATOMIC_ACQUIRE);
            uint32_t delta = (live >= wb) ? (live - wb) : live;
            if (delta >= (uint32_t)w->walkick_frames) need_maint = true;
        }
        if (need_maint && pthread_mutex_trylock(&w->mu) == 0) {
            if (w->state == 0 || w->state == 8) {
                w->maint_return_state = w->state;
                w->state = 9;
                __atomic_store_n(&w->worker_busy, 1, __ATOMIC_RELEASE);
                pthread_cond_signal(&w->cv);
            } else if (w->state == 5) {
                if (w->hold_since_ms == 0) w->hold_since_ms = hp_mono_ms();
                w->state = 3;
                __atomic_store_n(&w->worker_busy, 1, __ATOMIC_RELEASE);
                pthread_cond_signal(&w->cv);
            }
            pthread_mutex_unlock(&w->mu);
        }
    }

    if (!w->force_frames ||
        __atomic_load_n(&w->wal_frames, __ATOMIC_ACQUIRE) < w->force_frames)
        return false;

    pthread_mutex_lock(&w->mu);
    if ((w->state != 0 && w->state != 1 && w->state != 5 && w->state != 8) ||
        __atomic_load_n(&w->wal_frames, __ATOMIC_ACQUIRE) < w->force_frames) {
        pthread_mutex_unlock(&w->mu);
        return false;
    }
    w->state = 7;
    w->hold_since_ms = 0;
    __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
    uint64_t generation = __atomic_load_n(&w->wal_generation, __ATOMIC_ACQUIRE);
    pthread_mutex_unlock(&w->mu);

    struct timespec started, ended;
    clock_gettime(CLOCK_MONOTONIC, &started);
    int nlog = -1, ndone = -1;
    int rc = sqlite3_wal_checkpoint_v2(db, "main", SQLITE_CHECKPOINT_PASSIVE,
                                       &nlog, &ndone);
    bool full = rc == SQLITE_OK && nlog >= 0 && ndone >= nlog;
    if (rc == SQLITE_OK && ndone > 0) {
        hp_ckpt_drop_copied_wal(w, ndone);
        if (full && w->db_drop_ms > 0 && w->db_ro_fd >= 0) {
            (void)posix_fadvise(w->db_ro_fd, 0, 0, POSIX_FADV_DONTNEED);
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &ended);
    int64_t elapsed_us = (int64_t)(ended.tv_sec - started.tv_sec) * 1000000 +
                         (ended.tv_nsec - started.tv_nsec) / 1000;

    pthread_mutex_lock(&w->mu);
    if (rc == SQLITE_OK && ndone >= 0) {
        __atomic_store_n(&w->copied_mark, (uint32_t)ndone, __ATOMIC_RELEASE);
    }
    if (full && __atomic_load_n(&w->wal_generation, __ATOMIC_ACQUIRE) == generation) {
        __atomic_store_n(&w->need_read_release, 1, __ATOMIC_RELEASE);
    }
    if (w->state == 7) {
        if (full && w->restart_wait && nlog > 0) {
            w->state = 8;
            w->restart_frames = (uint32_t)nlog;
        } else {
            w->state = 0;
        }
        __atomic_store_n(&w->active_flag, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&w->mu);
    if (w->stats_enabled)
        fprintf(stderr, "[sqlite-ckpt] mode=forced rc=%d log=%d done=%d full=%d us=%lld\n",
                rc, nlog, ndone, full ? 1 : 0, (long long)elapsed_us);
    return full;
}
#else
static const char *hp_wal_vfs_register(const char *base) { (void)base; return NULL; }
#endif

/* ==== Public SQLite Builtins ==== */

bool hp_sqlite_configure_cache_t(int64_t slots) {
    return hp_sqlite_configure_cache_impl(slots);
}
hval hpbi_sqlite_configure_cache(hval slotsv) {
    return hp_of_bool(hp_sqlite_configure_cache_impl(hp_val_to_int(slotsv)));
}

bool hp_sqlite_drop_os_cache_t(int64_t dbv) {
#if !defined(_WIN32)
    sqlite3 *db = (sqlite3 *)(intptr_t)dbv;
    if (!db) return false;
    if (hp_db_ro_owner == db && hp_db_ro_fd >= 0) {
        return posix_fadvise(hp_db_ro_fd, 0, 0, POSIX_FADV_DONTNEED) == 0;
    }
    if (hp_sqlite_ckpt.main_db == db && hp_sqlite_ckpt.db_ro_fd >= 0) {
        return posix_fadvise(hp_sqlite_ckpt.db_ro_fd, 0, 0, POSIX_FADV_DONTNEED) == 0;
    }
    return false;
#else
    (void)dbv;
    return false;
#endif
}
hval hpbi_sqlite_drop_os_cache(hval dbv) {
    return hp_of_bool(hp_sqlite_drop_os_cache_t(hp_val_to_int(dbv)));
}

static hval hpbi_sqlite_open_impl(hval path, hval vfs) {
    hstr *p = hp_val_to_str(path);
    hstr *v = vfs.tag == HV_STR ? hp_val_to_str(vfs) : NULL;
    sqlite3 *db = NULL;
    if (!hp_sqlite_ensure_init()) return hp_of_int(0);
    const char *vfs_name = (v && v->len) ? v->data : NULL;
    const char *co = getenv("HPHP_SQLITE_WAL_COALESCE");
    if (co && strcmp(co, "1") == 0) {
        vfs_name = hp_wal_vfs_register(vfs_name);
        if (!vfs_name) return hp_of_int(0);
    }
    int rc = sqlite3_open_v2(p->data, &db,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX,
                             vfs_name);
    if (rc != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return hp_of_int(0);
    }
    hp_pcache_maybe_enable_4k(db);
#if !defined(_WIN32)
    if (p->data[0] != '\0' && p->data[0] != ':') {
        hp_db_ro_track(db, p->data);
        const char *ce = getenv("HPHP_SQLITE_CHUNK_MB");
        int chunk_mb = (ce && *ce) ? atoi(ce) : 64;
        if (chunk_mb > 0 && chunk_mb <= 512) {
            int chunk_sz = chunk_mb * 1024 * 1024;
            (void)sqlite3_file_control(db, "main", SQLITE_FCNTL_CHUNK_SIZE, &chunk_sz);
        }
    }
#endif
    return hp_of_int((int64_t)(intptr_t)db);
}

hval hpbi_sqlite_open(hval path) {
    hval nullv = { .tag = HV_NULL, .u.i = 0 };
    return hpbi_sqlite_open_impl(path, nullv);
}
hval hpbi_sqlite_open_safe(hval path) {
    if (path.tag != HV_STR || !path.u.s) return hp_of_int(0);
    return hpbi_sqlite_open(path);
}
hval hpbi_sqlite_open_vfs(hval path, hval vfs) {
    return hpbi_sqlite_open_impl(path, vfs);
}

hval hpbi_sqlite_bg_checkpoint_start(hval dbv, hval pathv, hval framesv, hval holdv) {
#if !defined(_WIN32)
    HpSqliteCkpt *w = &hp_sqlite_ckpt;
    sqlite3 *db = hp_sqlite_db(dbv), *ckdb = NULL;
    hstr *path = hp_val_to_str(pathv);
    int frames = (int)hp_val_to_int(framesv);
    int hold_ms = (int)hp_val_to_int(holdv);
    if (!db || !path || frames < 1 || hold_ms < 1 || sqlite3_threadsafe() == 0 || w->started)
        return hp_of_bool(false);

    sqlite3_vfs *vfs = NULL;
    if (sqlite3_file_control(db, "main", SQLITE_FCNTL_VFS_POINTER, &vfs) != SQLITE_OK)
        vfs = NULL;
    const char *ck_vfs_name = vfs ? vfs->zName : NULL;
    const char *ckvfs_env = getenv("HPHP_SQLITE_CKPT_VFS");
    if (!(ckvfs_env && ckvfs_env[0] == '0' && ckvfs_env[1] == '\0')) {
        const char *reg = hp_ck_vfs_register(vfs);
        if (reg) ck_vfs_name = reg;
    }

    int rc = sqlite3_open_v2(path->data, &ckdb,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX,
                             ck_vfs_name);
    if (rc != SQLITE_OK) {
        if (ckdb) sqlite3_close(ckdb);
        return hp_of_bool(false);
    }
    sqlite3_busy_timeout(ckdb, 5000);
    {
        const char *ce = getenv("HPHP_SQLITE_CHUNK_MB");
        int chunk_mb = (ce && *ce) ? atoi(ce) : 64;
        if (chunk_mb > 0 && chunk_mb <= 512) {
            int chunk_sz = chunk_mb * 1024 * 1024;
            (void)sqlite3_file_control(ckdb, "main", SQLITE_FCNTL_CHUNK_SIZE, &chunk_sz);
        }
    }
    if (sqlite3_exec(ckdb,
                     "PRAGMA synchronous=NORMAL; PRAGMA wal_autocheckpoint=0; PRAGMA journal_size_limit=-1",
                     NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_close(ckdb);
        return hp_of_bool(false);
    }
    int ckpt_cache = 16;
    const char *cache_env = getenv("HPHP_SQLITE_CKPT_CACHE");
    if (cache_env && *cache_env) {
        int v = atoi(cache_env);
        if (v >= -65536 && v <= 65536 && v != 0) ckpt_cache = v;
    }
    char cache_pragma[48];
    snprintf(cache_pragma, sizeof cache_pragma, "PRAGMA cache_size=%d", ckpt_cache);
    if (sqlite3_exec(ckdb, cache_pragma, NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_close(ckdb);
        return hp_of_bool(false);
    }
    memset(&w->thread, 0, sizeof w->thread);
    w->main_db = db;
    w->ckpt_db = ckdb;
    w->threshold_frames = frames;
    w->max_hold_ms = hold_ms;
    w->hold_frames = 524288u; /* ~2 GiB default soft hold (never stalls 2-min/5-min probes) */
    const char *hf_env = getenv("HPHP_CKPT_HOLD_FRAMES");
    if (hf_env && *hf_env) {
        long v = strtol(hf_env, NULL, 10);
        if (v == 0 || (v >= 256 && v <= 4194304)) w->hold_frames = (uint32_t)v;
    }
    w->force_frames = 0u; /* disabled by default: NEVER freeze event loop with sync ckpt! */
    const char *force_env = getenv("HPHP_CKPT_FORCE_FRAMES");
    if (force_env && *force_env) {
        long v = strtol(force_env, NULL, 10);
        if (v == 0 || (v >= 256 && v <= 4194304)) w->force_frames = (uint32_t)v;
    }
    w->base_nice = 19; /* matches #1 FicshScript CKNICE=19: 1.4% CFS share -> zero p99 spikes */
    const char *nice_env = getenv("HPHP_CKPT_NICE");
    if (nice_env && *nice_env) {
        int v = atoi(nice_env);
        if (v >= 0 && v <= 19) w->base_nice = v;
    }
    w->boost_nice = 10;
    const char *bn_env = getenv("HPHP_CKPT_BOOST_NICE");
    if (bn_env && *bn_env) {
        int v = atoi(bn_env);
        if (v >= 0 && v <= 19) w->boost_nice = v;
    }
    w->boost_frames = 65536u; /* ~256 MiB uncopied behind -> self-protecting nice boost */
    const char *bf_env = getenv("HPHP_CKPT_BOOST_FRAMES");
    if (bf_env && *bf_env) {
        long v = strtol(bf_env, NULL, 10);
        if (v == 0 || (v >= 1024 && v <= 4194304)) w->boost_frames = (uint32_t)v;
    }
    const char *st_env = getenv("HPHP_STATS");
    w->stats_enabled = (st_env && st_env[0] == '1' && st_env[1] == '\0') ? 1 : 0;
    if (hp_db_ro_owner == db && hp_db_ro_fd >= 0) {
        w->db_ro_fd = hp_db_ro_fd;
        w->db_ro_fd_owned = 0;
    } else {
        w->db_ro_fd = hp_open_rdonly_cloexec(path->data);
        w->db_ro_fd_owned = (w->db_ro_fd >= 0);
    }
    w->wal_ro_fd = -1;
    snprintf(w->wal_path, sizeof w->wal_path, "%s-wal", path->data);
    int walkick_mb = 2;
    const char *wk_env = getenv("HPHP_WALKICK_MB");
    if (wk_env && *wk_env) {
        int v = atoi(wk_env);
        if (v >= 0 && v <= 64) walkick_mb = v;
    }
    w->walkick_frames = walkick_mb * 256;
    w->walkick_bytes = (int64_t)walkick_mb * 1048576;
    int64_t db_drop_ms = 2000;
    const char *dd_env = getenv("HPHP_DBDROP_MS");
    if (dd_env && *dd_env) {
        long v = strtol(dd_env, NULL, 10);
        if (v >= 0 && v <= 60000) db_drop_ms = (int64_t)v;
    }
    w->db_drop_ms = db_drop_ms;
    __atomic_store_n(&w->last_db_drop_ms, hp_mono_ms(), __ATOMIC_RELEASE);
    w->tick_div = 0;
    __atomic_store_n(&w->wb_frames, 0u, __ATOMIC_RELEASE);
    w->wb_off = 0;
    w->wal_dropped_off = 0;
    w->worker_copied = 0;
    __atomic_store_n(&w->copied_mark, 0u, __ATOMIC_RELEASE);
    w->maint_return_state = 0;
    w->pending_bulk = 0;
    w->hold_cooldown_until_ms = 0;
    w->ckpt_slices_evicted = 0;
    w->wal_bytes_evicted = 0;
    w->db_drops = 0;

    __atomic_store_n(&w->wal_frames, 0, __ATOMIC_RELEASE);
    w->wal_generation = 0;
    w->hold_since_ms = 0;
    const char *restart_env = getenv("HPHP_CKPT_RESTART");
    w->restart_wait = !(restart_env && strcmp(restart_env, "0") == 0);
    w->restart_frames = 0;
    w->restarts = 0;
    w->state = 0;
    __atomic_store_n(&w->active_flag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->hold_flag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->worker_busy, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&w->need_read_release, 0, __ATOMIC_RELEASE);
    if (sqlite3_wal_autocheckpoint(db, 0) != SQLITE_OK) {
        sqlite3_close(ckdb);
        hp_sqlite_ckpt_close_ro_fds();
        w->main_db = w->ckpt_db = NULL;
        return hp_of_bool(false);
    }
    if (pthread_create(&w->thread, NULL, hp_sqlite_ckpt_main, w) != 0) {
        sqlite3_close(ckdb);
        hp_sqlite_ckpt_close_ro_fds();
        w->main_db = w->ckpt_db = NULL;
        return hp_of_bool(false);
    }
    w->started = 1;
    sqlite3_wal_hook(db, hp_sqlite_wal_hook, w);
    return hp_of_bool(true);
#else
    (void)dbv; (void)pathv; (void)framesv; (void)holdv;
    return hp_of_bool(false);
#endif
}

hval hpbi_sqlite_bg_checkpoint_hold(hval dbv) {
#if !defined(_WIN32)
    if (hp_sqlite_db(dbv) != hp_sqlite_ckpt.main_db || !hp_sqlite_ckpt.started)
        return hp_of_bool(false);
    return hp_of_bool(hp_sqlite_ckpt_hold());
#else
    (void)dbv;
    return hp_of_bool(false);
#endif
}

hval hpbi_sqlite_bg_checkpoint_tick(hval dbv) {
#if !defined(_WIN32)
    return hp_of_bool(hp_sqlite_ckpt_tick(hp_sqlite_db(dbv)));
#else
    (void)dbv;
    return hp_of_bool(false);
#endif
}

hval hpbi_sqlite_bg_checkpoint_active(hval dbv) {
#if !defined(_WIN32)
    HpSqliteCkpt *w = &hp_sqlite_ckpt;
    if (hp_sqlite_db(dbv) != w->main_db || !w->started) return hp_of_bool(false);
    /* Return true while writes are held OR as a one-shot pulse on checkpoint kick /
     * full catch-up so main.hphp releases carried-over read tx ONCE instead of
     * thrashing close_bt_cursors() thousands of times during a PASSIVE pass. */
    if (__atomic_load_n(&w->hold_flag, __ATOMIC_ACQUIRE) != 0) return hp_of_bool(true);
    if (__atomic_load_n(&w->need_read_release, __ATOMIC_ACQUIRE) != 0) {
        return hp_of_bool(__atomic_exchange_n(&w->need_read_release, 0, __ATOMIC_ACQ_REL) != 0);
    }
    return hp_of_bool(false);
#else
    (void)dbv;
    return hp_of_bool(false);
#endif
}

hval hpbi_sqlite_close(hval dbv) {
    sqlite3 *db = hp_sqlite_db(dbv);
    if (!db) return hp_of_bool(false);
#if !defined(_WIN32)
    int had_ckpt = (hp_sqlite_ckpt.started && hp_sqlite_ckpt.main_db == db);
    hp_sqlite_ckpt_stop(db);
#endif
    int rc = sqlite3_close(db);
#if !defined(_WIN32)
    if (had_ckpt) hp_sqlite_ckpt_close_ro_fds();
    hp_db_ro_release_after_close(db);
#endif
    return hp_of_bool(rc == SQLITE_OK);
}

hval hpbi_sqlite_exec(hval dbv, hval sql) {
    sqlite3 *db = hp_sqlite_db(dbv);
    if (!db) return hp_of_bool(false);
    hstr *s = hp_val_to_str(sql);
    bool diag = hp_diag_enabled();
    uint64_t t0 = diag ? hp_diag_now_ns() : 0;
    int rc = sqlite3_exec(db, s->data, NULL, NULL, NULL);
    if (diag) {
        uint64_t t1 = hp_diag_now_ns();
        hp_sql_exec_ns += t1 >= t0 ? t1 - t0 : 0;
        hp_sql_exec_calls++;
        if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED) hp_sql_busy++;
    }
    return hp_of_bool(rc == SQLITE_OK);
}

hval hpbi_sqlite_status(hval dbv) {
    sqlite3 *db = hp_sqlite_db(dbv);
    int hit = 0, miss = 0, write = 0, spill = 0;
    int cache = 0, schema = 0, stmt = 0, hi = 0;
    if (!db) return hp_of_str(hp_str_new("{}", 2));
    (void)sqlite3_db_status(db, SQLITE_DBSTATUS_CACHE_HIT, &hit, &hi, 1);
    (void)sqlite3_db_status(db, SQLITE_DBSTATUS_CACHE_MISS, &miss, &hi, 1);
    (void)sqlite3_db_status(db, SQLITE_DBSTATUS_CACHE_WRITE, &write, &hi, 1);
    (void)sqlite3_db_status(db, SQLITE_DBSTATUS_CACHE_SPILL, &spill, &hi, 1);
    (void)sqlite3_db_status(db, SQLITE_DBSTATUS_CACHE_USED, &cache, &hi, 0);
    (void)sqlite3_db_status(db, SQLITE_DBSTATUS_SCHEMA_USED, &schema, &hi, 0);
    (void)sqlite3_db_status(db, SQLITE_DBSTATUS_STMT_USED, &stmt, &hi, 0);
    uint64_t step_ns = hp_sql_step_ns, read_ns = hp_sql_read_ns;
    uint64_t write_ns = hp_sql_write_ns, txn_ns = hp_sql_txn_ns;
    uint64_t exec_ns = hp_sql_exec_ns, step_calls = hp_sql_step_calls;
    uint64_t exec_calls = hp_sql_exec_calls, busy = hp_sql_busy;
    hp_sql_step_ns = hp_sql_read_ns = hp_sql_write_ns = hp_sql_txn_ns = 0;
    hp_sql_exec_ns = hp_sql_step_calls = hp_sql_exec_calls = hp_sql_busy = 0;
    char tmp[640];
    int n = snprintf(tmp, sizeof tmp,
        "{\"cache_hit\":%d,\"cache_miss\":%d,\"cache_write\":%d,\"cache_spill\":%d,"
        "\"cache_used_bytes\":%d,\"schema_used_bytes\":%d,\"stmt_used_bytes\":%d,"
        "\"step_calls\":%llu,\"step_ns\":%llu,\"read_ns\":%llu,\"write_ns\":%llu,"
        "\"txn_ns\":%llu,\"exec_calls\":%llu,\"exec_ns\":%llu,\"busy_locked\":%llu}",
        hit, miss, write, spill, cache, schema, stmt,
        (unsigned long long)step_calls, (unsigned long long)step_ns,
        (unsigned long long)read_ns, (unsigned long long)write_ns,
        (unsigned long long)txn_ns, (unsigned long long)exec_calls,
        (unsigned long long)exec_ns, (unsigned long long)busy);
    if (n < 0) n = 0;
    if ((size_t)n >= sizeof tmp) n = (int)sizeof tmp - 1;
    return hp_of_str(hp_str_new(tmp, (size_t)n));
}

hval hpbi_sqlite_prepare(hval dbv, hval sql) {
    sqlite3 *db = hp_sqlite_db(dbv);
    if (!db) return hp_of_int(0);
    hstr *s = hp_val_to_str(sql);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v3(db, s->data, (int)s->len, SQLITE_PREPARE_PERSISTENT, &st, NULL) != SQLITE_OK) {
        if (st) sqlite3_finalize(st);
        return hp_of_int(0);
    }
    return hp_of_int((int64_t)(intptr_t)st);
}
hval hpbi_sqlite_prepare_safe(hval dbv, hval sql) {
    if (dbv.tag != HV_INT || dbv.u.i == 0 || sql.tag != HV_STR || !sql.u.s)
        return hp_of_int(0);
    return hpbi_sqlite_prepare(dbv, sql);
}

hval hpbi_sqlite_finalize(hval stv) {
    sqlite3_stmt *st = hp_sqlite_stmt(stv);
    if (!st) return hp_of_bool(false);
    return hp_of_bool(sqlite3_finalize(st) == SQLITE_OK);
}

hval hpbi_sqlite_bind_int(hval stv, hval idx, hval v) {
    sqlite3_stmt *st = hp_sqlite_stmt(stv);
    if (!st) return hp_of_bool(false);
    return hp_of_bool(sqlite3_bind_int64(st, (int)hp_val_to_int(idx),
                                         hp_val_to_int(v)) == SQLITE_OK);
}

hval hpbi_sqlite_bind_text(hval stv, hval idx, hval v) {
    sqlite3_stmt *st = hp_sqlite_stmt(stv);
    if (!st) return hp_of_bool(false);
    hstr *s = hp_val_to_str(v);
    return hp_of_bool(sqlite3_bind_text(st, (int)hp_val_to_int(idx),
                                        s->data, (int)s->len,
                                        SQLITE_TRANSIENT) == SQLITE_OK);
}

bool hp_sqlite_bind_bytes_t(int64_t stv, int64_t idx, int64_t ptr, int64_t len) {
    sqlite3_stmt *st = (sqlite3_stmt *)(intptr_t)stv;
    if (!st || (len > 0 && ptr == 0) || len < 0) return false;
    const char *p = (len > 0) ? (const char *)(intptr_t)ptr : "";
    return sqlite3_bind_text(st, (int)idx, p, (int)len, SQLITE_TRANSIENT) == SQLITE_OK;
}
hval hpbi_sqlite_bind_bytes(hval stv, hval idx, hval ptr, hval len) {
    return hp_of_bool(hp_sqlite_bind_bytes_t(
        hp_val_to_int(stv), hp_val_to_int(idx),
        hp_val_to_int(ptr), hp_val_to_int(len)));
}

hval hpbi_sqlite_step(hval stv) {
    return hp_of_int(hp_sqlite_step_timed(hp_sqlite_stmt(stv)));
}

hval hpbi_sqlite_reset(hval stv) {
    sqlite3_stmt *st = hp_sqlite_stmt(stv);
    if (!st) return hp_of_int(SQLITE_MISUSE);
    return hp_of_int(sqlite3_reset(st));
}

hval hpbi_sqlite_clear_bindings(hval stv) {
    sqlite3_stmt *st = hp_sqlite_stmt(stv);
    if (!st) return hp_of_bool(false);
    return hp_of_bool(sqlite3_clear_bindings(st) == SQLITE_OK);
}

hval hpbi_sqlite_column_text(hval stv, hval col) {
    sqlite3_stmt *st = hp_sqlite_stmt(stv);
    if (!st) return hp_of_str(hp_str_lit(""));
    int i = (int)hp_val_to_int(col);
    const unsigned char *p = sqlite3_column_text(st, i);
    int n = sqlite3_column_bytes(st, i);
    if (!p) return hp_of_str(hp_str_lit(""));
    return hp_of_str(hp_str_new((const char *)p, (size_t)n));
}

hval hpbi_sqlite_column_int(hval stv, hval col) {
    sqlite3_stmt *st = hp_sqlite_stmt(stv);
    if (!st) return hp_of_int(0);
    return hp_of_int((int64_t)sqlite3_column_int64(st, (int)hp_val_to_int(col)));
}

hval hpbi_sqlite_changes(hval dbv) {
    sqlite3 *db = hp_sqlite_db(dbv);
    return hp_of_int(db ? (int64_t)sqlite3_changes(db) : 0);
}

hval hpbi_sqlite_last_insert_rowid(hval dbv) {
    sqlite3 *db = hp_sqlite_db(dbv);
    return hp_of_int(db ? (int64_t)sqlite3_last_insert_rowid(db) : 0);
}

hval hpbi_sqlite_errmsg(hval dbv) {
    sqlite3 *db = hp_sqlite_db(dbv);
    return hp_of_str(hp_str_cstr(db ? sqlite3_errmsg(db) : ""));
}

hval hpbi_sqlite_extended_errcode(hval dbv) {
    sqlite3 *db = hp_sqlite_db(dbv);
    return hp_of_int(db ? (int64_t)sqlite3_extended_errcode(db) : SQLITE_MISUSE);
}

hval hpbi_sqlite_is_lock_error(hval dbv) {
    sqlite3 *db = hp_sqlite_db(dbv);
    int primary = db ? (sqlite3_errcode(db) & 0xff) : SQLITE_OK;
    return hp_of_bool(primary == SQLITE_BUSY || primary == SQLITE_LOCKED);
}

hval hpbi_sqlite_busy_timeout(hval dbv, hval ms) {
    sqlite3 *db = hp_sqlite_db(dbv);
    if (!db) return hp_of_bool(false);
    return hp_of_bool(sqlite3_busy_timeout(db, (int)hp_val_to_int(ms)) == SQLITE_OK);
}

/* ==== Unboxed typed fast-path twins (*_t) ==== */
bool hp_bt_close_t(int64_t h) { if (hp_bt_close_impl) hp_bt_close_impl((void *)(intptr_t)h); return true; }
int64_t hp_bt_last_t(int64_t h) { return hp_bt_last_impl ? hp_bt_last_impl((void *)(intptr_t)h) : -1; }
int64_t hp_bt_first_t(int64_t h) { return hp_bt_first_impl ? hp_bt_first_impl((void *)(intptr_t)h) : -1; }
int64_t hp_bt_prev_t(int64_t h) { return hp_bt_prev_impl ? hp_bt_prev_impl((void *)(intptr_t)h) : 0; }
int64_t hp_bt_next_t(int64_t h) { return hp_bt_next_impl ? hp_bt_next_impl((void *)(intptr_t)h) : 0; }
int64_t hp_bt_seek_t(int64_t h, int64_t rowid) {
    return hp_bt_seek_impl ? hp_bt_seek_impl((void *)(intptr_t)h, (sqlite3_int64)rowid) : -1;
}
int64_t hp_bt_seek_slot_t(int64_t h, int64_t slot, int64_t rowid) {
    return hp_bt_seek_slot_impl ? hp_bt_seek_slot_impl((void *)(intptr_t)h, (int)slot, (sqlite3_int64)rowid) : -1;
}
int64_t hp_bt_fetch_slot_t(int64_t h, int64_t slot, int64_t rowid, int64_t out) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)out;
    if (!hp_bt_fetch_slot_impl || !a || !a->leased || a->cap < 2) return -1;
    return hp_bt_fetch_slot_impl((void *)(intptr_t)h, (int)slot, (sqlite3_int64)rowid, &a->v[0], &a->v[1]);
}
int64_t hp_bt_fetch_sorted_t(int64_t h, int64_t rowid, int64_t out) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)out;
    if (!hp_bt_fetch_sorted_impl || !a || !a->leased || a->cap < 2) return -1;
    return hp_bt_fetch_sorted_impl((void *)(intptr_t)h, (sqlite3_int64)rowid, &a->v[0], &a->v[1]);
}
int64_t hp_bt_count_key_t(int64_t h, int64_t key) {
    return hp_bt_count_key_impl ? (int64_t)hp_bt_count_key_impl((void *)(intptr_t)h, (sqlite3_int64)key) : -1;
}
int64_t hp_bt_count_range_t(int64_t h, int64_t lo, int64_t hi, int64_t out) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)out;
    if (!hp_bt_count_range_impl || !a) return -1;
    return (int64_t)hp_bt_count_range_impl((void *)(intptr_t)h, (sqlite3_int64)lo, (sqlite3_int64)hi, a->v, a->cap);
}
int64_t hp_bt_rowid_t(int64_t h) {
    return hp_bt_rowid_impl ? (int64_t)hp_bt_rowid_impl((void *)(intptr_t)h) : -1;
}
int64_t hp_bt_payload_ptr_t(int64_t h) {
    int n = 0;
    const unsigned char *p;
    if (!hp_bt_payload_impl) return 0;
    p = hp_bt_payload_impl((void *)(intptr_t)h, &n);
    return (int64_t)(intptr_t)p;
}
int64_t hp_bt_payload_size_t(int64_t h) {
    return hp_bt_payload_size_impl ? hp_bt_payload_size_impl((void *)(intptr_t)h) : 0;
}
int64_t hp_bt_payload_pin_t(int64_t h) {
    return (int64_t)(intptr_t)(hp_bt_payload_pin_impl ? hp_bt_payload_pin_impl((void *)(intptr_t)h) : 0);
}
bool hp_bt_page_release_t(int64_t pin) {
    if (hp_bt_page_release_impl) hp_bt_page_release_impl((void *)(intptr_t)pin);
    return true;
}
int64_t hp_bt_multi_seek_t(int64_t h, int64_t keys, int64_t count) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)keys;
    if (!hp_bt_multi_seek_impl || !a || !a->leased || count < 1 || count > a->cap)
        return 0;
    return (int64_t)(intptr_t)hp_bt_multi_seek_impl((void *)(intptr_t)h, a->v, (int)count);
}
bool hp_bt_multi_seek_slots_t(int64_t h, int64_t keys, int64_t slots, int64_t count, int64_t hits) {
    hp_iarr_t *ak = (hp_iarr_t *)(intptr_t)keys;
    hp_iarr_t *as = (hp_iarr_t *)(intptr_t)slots;
    hp_iarr_t *ao = (hp_iarr_t *)(intptr_t)hits;
    if (!hp_bt_multi_seek_slots_impl || !ak || !as || !ao ||
        !ak->leased || !as->leased || !ao->leased || count < 1 || count > ak->cap || count > as->cap)
        return false;
    return hp_bt_multi_seek_slots_impl((void *)(intptr_t)h, ak->v, as->v, (int)count, ao->v, ao->cap) != 0;
}
int64_t hp_bt_tail_t(int64_t h, int64_t count) {
    if (!hp_bt_tail_impl || count < 1 || count > 64) return 0;
    return (int64_t)(intptr_t)hp_bt_tail_impl((void *)(intptr_t)h, (int)count);
}
int64_t hp_bt_tail_into_t(int64_t h, int64_t count, int64_t keys, int64_t hits) {
    hp_iarr_t *ak = (hp_iarr_t *)(intptr_t)keys;
    hp_iarr_t *ao = (hp_iarr_t *)(intptr_t)hits;
    if (!hp_bt_tail_into_impl || !ak || !ao || !ak->leased || !ao->leased || count < 1 || count > 64)
        return -1;
    return (int64_t)hp_bt_tail_into_impl((void *)(intptr_t)h, (int)count, ak->v, ak->cap, ao->v, ao->cap);
}
bool hp_bt_multi_payloads_t(int64_t result, int64_t out) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)out;
    if (!hp_bt_multi_payloads_impl || !a || !a->leased) return false;
    return hp_bt_multi_payloads_impl((void *)(intptr_t)result, a->v, a->cap) != 0;
}
int64_t hp_bt_multi_keys_t(int64_t result, int64_t out) {
    hp_iarr_t *a = (hp_iarr_t *)(intptr_t)out;
    if (!hp_bt_multi_keys_impl || !a || !a->leased) return -1;
    return hp_bt_multi_keys_impl((void *)(intptr_t)result, a->v, a->cap);
}
bool hp_bt_multi_release_t(int64_t result) {
    if (hp_bt_multi_release_impl) hp_bt_multi_release_impl((void *)(intptr_t)result);
    return true;
}
bool hp_sqlite_bind_int_t(int64_t stv, int64_t idx, int64_t v) {
    sqlite3_stmt *st = (sqlite3_stmt *)(intptr_t)stv;
    if (!st) return false;
    return sqlite3_bind_int64(st, (int)idx, (sqlite3_int64)v) == SQLITE_OK;
}
bool hp_sqlite_bind_text_t(int64_t stv, int64_t idx, hstr *s) {
    sqlite3_stmt *st = (sqlite3_stmt *)(intptr_t)stv;
    if (!st) return false;
    return sqlite3_bind_text(st, (int)idx, s->data, (int)s->len, SQLITE_TRANSIENT) == SQLITE_OK;
}
int64_t hp_sqlite_step_t(int64_t stv) {
    return hp_sqlite_step_timed((sqlite3_stmt *)(intptr_t)stv);
}
int64_t hp_sqlite_reset_t(int64_t stv) {
    sqlite3_stmt *st = (sqlite3_stmt *)(intptr_t)stv;
    if (!st) return SQLITE_MISUSE;
    return sqlite3_reset(st);
}
bool hp_sqlite_clear_bindings_t(int64_t stv) {
    sqlite3_stmt *st = (sqlite3_stmt *)(intptr_t)stv;
    if (!st) return false;
    return sqlite3_clear_bindings(st) == SQLITE_OK;
}
hstr *hp_sqlite_column_text_t(int64_t stv, int64_t col) {
    sqlite3_stmt *st = (sqlite3_stmt *)(intptr_t)stv;
    if (!st) return hp_str_lit("");
    int i = (int)col;
    const unsigned char *p = sqlite3_column_text(st, i);
    int n = sqlite3_column_bytes(st, i);
    if (!p) return hp_str_lit("");
    return hp_str_new((const char *)p, (size_t)n);
}
int64_t hp_sqlite_column_int_t(int64_t stv, int64_t col) {
    sqlite3_stmt *st = (sqlite3_stmt *)(intptr_t)stv;
    if (!st) return 0;
    return (int64_t)sqlite3_column_int64(st, (int)col);
}
int64_t hp_sqlite_changes_t(int64_t dbv) {
    sqlite3 *db = (sqlite3 *)(intptr_t)dbv;
    return db ? (int64_t)sqlite3_changes(db) : 0;
}
int64_t hp_sqlite_last_insert_rowid_t(int64_t dbv) {
    sqlite3 *db = (sqlite3 *)(intptr_t)dbv;
    return db ? (int64_t)sqlite3_last_insert_rowid(db) : 0;
}
bool hp_sqlite_is_lock_error_t(int64_t dbv) {
    sqlite3 *db = (sqlite3 *)(intptr_t)dbv;
    int primary = db ? (sqlite3_errcode(db) & 0xff) : SQLITE_OK;
    return primary == SQLITE_BUSY || primary == SQLITE_LOCKED;
}
bool hp_sqlite_bg_checkpoint_active_t(int64_t dbv) {
#if !defined(_WIN32)
    HpSqliteCkpt *w = &hp_sqlite_ckpt;
    if ((sqlite3 *)(intptr_t)dbv != w->main_db || !w->started) return false;
    if (__atomic_load_n(&w->hold_flag, __ATOMIC_ACQUIRE) != 0) return true;
    if (__builtin_expect(__atomic_load_n(&w->need_read_release, __ATOMIC_ACQUIRE) != 0, 0)) {
        return __atomic_exchange_n(&w->need_read_release, 0, __ATOMIC_ACQ_REL) != 0;
    }
    return false;
#else
    (void)dbv;
    return false;
#endif
}
bool hp_sqlite_bg_checkpoint_hold_t(int64_t dbv) {
#if !defined(_WIN32)
    if ((sqlite3 *)(intptr_t)dbv != hp_sqlite_ckpt.main_db || !hp_sqlite_ckpt.started)
        return false;
    return hp_sqlite_ckpt_hold();
#else
    (void)dbv;
    return false;
#endif
}
bool hp_sqlite_bg_checkpoint_tick_t(int64_t dbv) {
#if !defined(_WIN32)
    return hp_sqlite_ckpt_tick((sqlite3 *)(intptr_t)dbv);
#else
    (void)dbv;
    return false;
#endif
}
