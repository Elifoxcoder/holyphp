/* hphp_rt.c — HolyPHP runtime: values, strings, arrays (COW), exceptions.
 *
 * Memory model:
 *   - strings, arrays, closures and generated objects use reference counts
 *   - arrays use copy-on-write through owner-aware mutation helpers
 *   - generated code and runtime containers release their owned values
 *   - raw pointers only exist inside unsafe blocks; runtime helpers used
 *     there map directly onto C (malloc/free/memcpy/memset)
 *
 * POSIX: _DEFAULT_SOURCE must be defined before any system include (glibc
 * hides POSIX symbols under strict -std=c11 otherwise).
 */
#if !defined(_WIN32)
#define _DEFAULT_SOURCE 1
#endif

/* thread-local interpreter state (see hphp_thr.c): every worker thread
 * runs its own try-stack, exception slot and closure environment
 * (HP_THREAD_QUAL comes from hphp_rt.h) */
#include "hphp_rt.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include <stdatomic.h>
#include <pthread.h>
#if defined(__SSE2__) || defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h>
#define HP_HAVE_SSE2 1
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

/* ---------------- allocation & bounded small-object freelists ---------------- */
void *hp_alloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) {
        fprintf(stderr, "Fatal error: Allowed memory size exhausted\n");
        exit(255);
    }
    return p;
}

static inline void *hp_malloc_oom(size_t n) {
    void *p = malloc(n);
    if (__builtin_expect(!p, 0)) {
        fprintf(stderr, "Fatal error: Allowed memory size exhausted\n");
        exit(255);
    }
    return p;
}

#if defined(__x86_64__) && !defined(__cplusplus)
_Static_assert(sizeof(hobj) == 40, "hobj size ABI mismatch");
_Static_assert(offsetof(hobj, rc) == 0, "hobj.rc offset ABI mismatch");
_Static_assert(offsetof(hobj, slab_cls) == 4, "hobj.slab_cls offset ABI mismatch");
_Static_assert(offsetof(hobj, gc_slot) == 6, "hobj.gc_slot offset ABI mismatch");
_Static_assert(offsetof(hobj, drop) == 8, "hobj.drop offset ABI mismatch");
_Static_assert(offsetof(hobj, trace) == 16, "hobj.trace offset ABI mismatch");
_Static_assert(offsetof(hobj, gc) == 24, "hobj.gc offset ABI mismatch");
_Static_assert(offsetof(hobj, weak_refs) == 32, "hobj.weak_refs offset ABI mismatch");
_Static_assert(sizeof(hval) == 16, "hval size ABI mismatch");
_Static_assert(sizeof(harr) == 72, "harr size ABI mismatch");
_Static_assert(sizeof(hclosure) == 48, "hclosure size ABI mismatch");
#endif

/* Bounded LIFO size-class freelists for the hottest runtime objects:
 *   - harr (72B)
 *   - hval[4] (64B) & hval[8] (128B)
 *   - small hstr (cap=40 -> 64B, len<=39) & medium hstr (cap=104 -> 128B, len<=103)
 *   - user objects (<=64B, <=96B, <=128B, <=192B, <=256B) via hp_obj_new_fast/hp_free_rt
 * Every block is an individual malloc() allocation so external realloc/free
 * stays 100% valid, and strict per-class caps keep RSS completely flat.
 * Under HP_RUNTIME_NO_THREADS these are plain static globals (zero TLS cost).
 * Under MT they are _Thread_local with a pthread_key_t destructor that drains
 * worker caches on thread exit so spawned threads never leak. */
#define HP_STR_CAP_S 40u
#define HP_STR_CAP_M 104u
#define HP_OBJ_FL_CLASSES 5u

#ifdef HP_RUNTIME_NO_THREADS
#define HP_FL_CAP_HARR   1024u
#define HP_FL_CAP_HV4    1024u
#define HP_FL_CAP_HV8    1024u
#define HP_FL_CAP_STR_S  1024u
#define HP_FL_CAP_STR_M   512u
static const uint32_t hp_obj_fl_cap[HP_OBJ_FL_CLASSES] = {
    4096u, 4096u, 4096u, 1024u, 1024u
};
#else
#define HP_FL_CAP_HARR    256u
#define HP_FL_CAP_HV4     256u
#define HP_FL_CAP_HV8     256u
#define HP_FL_CAP_STR_S   256u
#define HP_FL_CAP_STR_M   128u
static const uint32_t hp_obj_fl_cap[HP_OBJ_FL_CLASSES] = {
    512u, 512u, 512u, 256u, 256u
};
#endif
static const size_t hp_obj_fl_size[HP_OBJ_FL_CLASSES] = {
    64u, 96u, 128u, 192u, 256u
};

typedef struct {
    void *head;
    uint32_t count;
} hp_freelist;

typedef struct {
    hp_freelist harr_fl;
    hp_freelist hv4_fl;
    hp_freelist hv8_fl;
    hp_freelist str_s_fl;
    hp_freelist str_m_fl;
    hp_freelist obj_fl[HP_OBJ_FL_CLASSES];
} hp_fl_cache;

#ifdef HP_RUNTIME_NO_THREADS
static hp_fl_cache hp_fl;
static inline void hp_fl_arm_dtor(void) { }
#else
static _Thread_local hp_fl_cache hp_fl;
static _Thread_local bool hp_fl_dtor_armed;
static pthread_key_t hp_fl_key;
static pthread_once_t hp_fl_key_once = PTHREAD_ONCE_INIT;

static void hp_fl_drain_one(hp_freelist *fl) {
    void *p = fl->head;
    while (p) {
        void *next = *(void **)p;
        free(p);
        p = next;
    }
    fl->head = NULL;
    fl->count = 0;
}

static void hp_fl_thread_dtor(void *arg) {
    hp_fl_cache *c = (hp_fl_cache *)arg;
    if (!c) return;
    hp_fl_drain_one(&c->harr_fl);
    hp_fl_drain_one(&c->hv4_fl);
    hp_fl_drain_one(&c->hv8_fl);
    hp_fl_drain_one(&c->str_s_fl);
    hp_fl_drain_one(&c->str_m_fl);
    for (unsigned i = 0; i < HP_OBJ_FL_CLASSES; i++) {
        hp_fl_drain_one(&c->obj_fl[i]);
    }
}

static void hp_fl_key_init(void) {
    pthread_key_create(&hp_fl_key, hp_fl_thread_dtor);
}

static bool hp_threads_started;
static inline void hp_fl_arm_dtor(void) {
    if (__builtin_expect(!hp_fl_dtor_armed, 0)) {
        pthread_once(&hp_fl_key_once, hp_fl_key_init);
        pthread_setspecific(hp_fl_key, &hp_fl);
        hp_fl_dtor_armed = true;
    }
}
#endif

static inline void *hp_fl_pop(hp_freelist *fl, size_t bytes) {
    void *p = fl->head;
    if (__builtin_expect(p != NULL, 1)) {
        fl->head = *(void **)p;
        fl->count--;
        return p;
    }
    return hp_malloc_oom(bytes);
}

static inline void hp_fl_push(hp_freelist *fl, void *p, uint32_t cap) {
    if (__builtin_expect(fl->count < cap, 1)) {
        hp_fl_arm_dtor();
        *(void **)p = fl->head;
        fl->head = p;
        fl->count++;
        return;
    }
    free(p);
}

/* Forward declarations for inline fast paths */
#if defined(__GNUC__)
#define HP_ALWAYS_INLINE __attribute__((always_inline)) static inline
#else
#define HP_ALWAYS_INLINE static inline
#endif
static inline bool hp_is_gc_tag(HKind tag) { return tag >= HV_ARR; }
HP_ALWAYS_INLINE void hp_val_rc_inc_inline(hval v);
HP_ALWAYS_INLINE void hp_val_rc_dec_inline(hval v);
HP_ALWAYS_INLINE uint32_t hp_str_hash_inline(hstr *s);
HP_ALWAYS_INLINE bool hp_str_eq_inline(hstr *a, hstr *b);

/* Single-entry MRU string-key map lookup cache (ST / single-thread only).
 * Turns the universal PHP `isset($m[$k]); $v = $m[$k]; $m[$k] = ...`
 * sequence from 3 full hash lookups into 1 lookup + 2 O(1) hits, matching
 * Rust's HashMap::get_mut() with 100% PHP semantics.
 * Soundness invariant: cleared on hp_str_free / hp_str_concat2 in-place
 * mutation / hp_arr_free / hp_arr_unset / hp_arr_pop / hp_arr_shift /
 * hp_arr_unshift / hp_arr_take / hp_runtime_thread_starting, AND validated
 * against both `hp_mru_slot < a->len` and `a->keys[slot].u.s == hp_mru_stored`
 * so even external hphp_std.c sort/clear calls can never produce a stale hit. */
static struct {
    harr *arr;
    hstr *key;
    hstr *stored;
    size_t slot;
} hp_mru;

HP_ALWAYS_INLINE void hp_mru_invalidate_arr(const harr *a) {
    if (__builtin_expect(a == hp_mru.arr, 0)) hp_mru.arr = NULL;
}
HP_ALWAYS_INLINE void hp_mru_invalidate_str(const hstr *s) {
    if (__builtin_expect(s == hp_mru.key || s == hp_mru.stored, 0)) hp_mru.arr = NULL;
}

/* Trial-deletion collector for identity-bearing objects, arrays and
 * closures. Each participant carries a node pointer in its header; tracing
 * callbacks expose only strong edges. */
struct hp_gc_node {
    void *ptr;
    uint32_t *rc;
    hp_gc_node **slot;
    void (*trace)(void *);
    void (*clear)(void *);
    void (*destroy)(void *);
    int64_t trial;
    bool marked;
    bool ephemeral;
    int32_t suspect_idx;
    uint64_t epoch;
    struct hp_gc_node *prev;
    struct hp_gc_node *next;
};

typedef struct hp_region_block {
    struct hp_region_block *next;
    size_t used, cap;
    max_align_t align;
    unsigned char data[];
} hp_region_block;

void hp_region_begin(hp_region *region) {
    if (region) region->blocks = region->current = region->tail =
        region->active_tail = NULL;
}

void hp_region_reset(hp_region *region) {
    if (!region) return;
    hp_region_block *active = (hp_region_block *)region->active_tail;
    if (!active) { region->current = region->blocks; return; }
    for (hp_region_block *block = (hp_region_block *)region->blocks;
         block; block = block->next) {
        block->used = 0;
        if (block == active) break;
    }
    region->current = region->blocks;
    region->active_tail = NULL;
}

static void *hp_region_alloc(hp_region *region, size_t size) {
    if (!region) return NULL;
    size_t align = _Alignof(max_align_t);
    size = (size + align - 1) & ~(align - 1);
    hp_region_block *block = (hp_region_block *)region->current;
    while (block && block->cap - block->used < size) block = block->next;
    if (!block) {
        size_t cap = size > 4096 ? size : 4096;
        hp_region_block *fresh = (hp_region_block *)malloc(
            offsetof(hp_region_block, data) + cap);
        if (!fresh) { fprintf(stderr, "Fatal error: out of memory\n"); exit(255); }
        fresh->next = NULL;
        fresh->used = 0;
        fresh->cap = cap;
        if (region->tail) ((hp_region_block *)region->tail)->next = fresh;
        else region->blocks = fresh;
        region->tail = fresh;
        block = fresh;
    }
    region->current = block;
    region->active_tail = block;
    void *out = block->data + block->used;
    block->used += size;
    return out;
}

void hp_region_end(hp_region *region) {
    if (!region) return;
    hp_region_block *block = (hp_region_block *)region->blocks;
    while (block) {
        hp_region_block *next = block->next;
        free(block);
        block = next;
    }
    region->blocks = region->current = region->tail = region->active_tail = NULL;
}

hstr *hp_region_str_copy(hp_region *region, const hstr *source) {
    size_t len = source ? source->len : 0;
    hstr *copy = (hstr *)hp_region_alloc(region, sizeof(*copy) + len + 1);
    if (__builtin_expect(!copy, 0)) return hp_null_str();
    copy->len = len;
    copy->cap = len + 1;
    atomic_init(&copy->hash, 0);
    copy->rc = UINT32_MAX; /* region lifetime, never individual RC release */
    if (len) hbuf_copy(copy->data, source->data, len);
    copy->data[len] = 0;
    return copy;
}
static hp_gc_node *hp_gc_nodes;
static size_t hp_gc_node_count;
static bool hp_gc_collecting;
#ifdef HP_RUNTIME_NO_THREADS
static unsigned hp_gc_drop_depth;
#else
static HP_THREAD_QUAL unsigned hp_gc_drop_depth;
#endif
static uint64_t hp_gc_epoch;
static hp_gc_node **hp_gc_work;
static size_t hp_gc_work_len, hp_gc_work_cap;
static enum { HP_GC_IDLE, HP_GC_GATHER, HP_GC_SUBTRACT, HP_GC_MARK } hp_gc_mode;
static bool hp_gc_oom;
#ifdef HP_RUNTIME_NO_THREADS
void hp_runtime_thread_starting(void) { }
static inline void hp_gc_lock(void) { }
static inline void hp_gc_unlock(void) { }
static inline uint32_t hp_rc_retain(uint32_t *rc) {
    uint32_t old = *rc;
    if (old != UINT32_MAX) *rc = old + 1;
    return old;
}
static inline uint32_t hp_rc_release(uint32_t *rc) {
    uint32_t old = *rc;
    if (old != 0 && old != UINT32_MAX) *rc = old - 1;
    return old;
}
static inline uint32_t hp_rc_count(uint32_t *rc) { return *rc; }
#else
static pthread_mutex_t hp_gc_mu;
static pthread_once_t hp_gc_mu_once = PTHREAD_ONCE_INIT;

void hp_runtime_thread_starting(void) {
    hp_mru.arr = NULL;
    hp_threads_started = true;
}

static void hp_gc_mu_init(void) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&hp_gc_mu, &attr);
    pthread_mutexattr_destroy(&attr);
}

static void hp_gc_lock(void) {
    if (!hp_threads_started) return;
    pthread_once(&hp_gc_mu_once, hp_gc_mu_init);
    pthread_mutex_lock(&hp_gc_mu);
}

static void hp_gc_unlock(void) {
    if (hp_threads_started) pthread_mutex_unlock(&hp_gc_mu);
}

static uint32_t hp_rc_retain(uint32_t *rc) {
    if (!hp_threads_started) {
        uint32_t old = *rc;
        if (old != UINT32_MAX) *rc = old + 1;
        return old;
    }
    uint32_t old = __atomic_load_n(rc, __ATOMIC_RELAXED);
    while (old != UINT32_MAX &&
           !__atomic_compare_exchange_n(rc, &old, old + 1, true,
               __ATOMIC_RELAXED, __ATOMIC_RELAXED)) { }
    return old;
}

static uint32_t hp_rc_release(uint32_t *rc) {
    if (!hp_threads_started) {
        uint32_t old = *rc;
        if (old != 0 && old != UINT32_MAX) *rc = old - 1;
        return old;
    }
    uint32_t old = __atomic_load_n(rc, __ATOMIC_RELAXED);
    while (old != 0 && old != UINT32_MAX &&
           !__atomic_compare_exchange_n(rc, &old, old - 1, true,
               __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) { }
    return old;
}

static inline uint32_t hp_rc_count(uint32_t *rc) {
    return hp_threads_started ? __atomic_load_n(rc, __ATOMIC_RELAXED) : *rc;
}
#endif

static bool hp_gc_work_push(hp_gc_node *node) {
    if (hp_gc_work_len == hp_gc_work_cap) {
        size_t cap = hp_gc_work_cap ? hp_gc_work_cap * 2 : 64;
        hp_gc_node **items = (hp_gc_node **)realloc(hp_gc_work, cap * sizeof(*items));
        if (!items) return false;
        hp_gc_work = items;
        hp_gc_work_cap = cap;
    }
    hp_gc_work[hp_gc_work_len++] = node;
    return true;
}

static hp_gc_node *hp_gc_free_head;
static uint32_t hp_gc_free_count;
#define HP_GC_NODE_FL_CAP 512u
#define HP_GC_SUSPECT_TRIGGER 256u
#define HP_GC_OBJ_SUSPECT_MIN 256u
#define HP_GC_OBJ_SUSPECT_MAX 65534u
static hp_gc_node *hp_gc_suspects[HP_GC_SUSPECT_TRIGGER];
static size_t hp_gc_suspect_len;
static hobj **hp_gc_obj_suspects;
static size_t hp_gc_obj_suspect_len;
static size_t hp_gc_obj_suspect_cap;
static size_t hp_gc_obj_threshold = HP_GC_OBJ_SUSPECT_MIN;

static inline void hp_gc_obj_suspect_remove_locked(hobj *h) {
    uint16_t slot = h->gc_slot;
    if (__builtin_expect(slot == 0u, 1)) return;
    size_t si = (size_t)(slot - 1u);
    size_t last = --hp_gc_obj_suspect_len;
    if (si != last) {
        hobj *moved = hp_gc_obj_suspects[last];
        hp_gc_obj_suspects[si] = moved;
        moved->gc_slot = (uint16_t)(si + 1u);
    }
    h->gc_slot = 0u;
}

static void hp_gc_suspect_remove_locked(hp_gc_node *node) {
    if (node->suspect_idx >= 0) {
        size_t si = (size_t)node->suspect_idx;
        size_t last = --hp_gc_suspect_len;
        if (si != last) {
            hp_gc_node *moved = hp_gc_suspects[last];
            hp_gc_suspects[si] = moved;
            moved->suspect_idx = (int32_t)si;
        }
        node->suspect_idx = -1;
    }
}

static void hp_gc_unregister(hp_gc_node **slot) {
    if (!slot || !*slot) return;
    hp_gc_lock();
    if (!*slot) { hp_gc_unlock(); return; }
    hp_gc_node *node = *slot;
    hp_gc_suspect_remove_locked(node);
    if (node->prev) node->prev->next = node->next;
    else if (hp_gc_nodes == node) hp_gc_nodes = node->next;
    if (node->next) node->next->prev = node->prev;
    if (hp_gc_node_count) hp_gc_node_count--;
    *slot = NULL;
    if (hp_gc_free_count < HP_GC_NODE_FL_CAP) {
        node->next = hp_gc_free_head;
        hp_gc_free_head = node;
        hp_gc_free_count++;
    } else {
        free(node);
    }
    hp_gc_unlock();
}

#ifdef HP_RUNTIME_NO_THREADS
static bool hp_gc_deferring_free;
#else
static HP_THREAD_QUAL bool hp_gc_deferring_free;
#endif
static void **hp_gc_deferred;
static size_t hp_gc_deferred_len, hp_gc_deferred_cap;

static void hp_gc_defer_free_push(void *p) {
    if (hp_gc_deferred_len == hp_gc_deferred_cap) {
        size_t cap = hp_gc_deferred_cap ? hp_gc_deferred_cap * 2 : 64;
        void **items = (void **)realloc(hp_gc_deferred, cap * sizeof(*items));
        if (!items) return; /* OOM during cycle teardown: avoid UAF */
        hp_gc_deferred = items;
        hp_gc_deferred_cap = cap;
    }
    hp_gc_deferred[hp_gc_deferred_len++] = p;
}

static inline uint16_t hp_obj_size_class(size_t sz) {
    if (__builtin_expect(sz <= 64u, 0))  return 1u;
    if (__builtin_expect(sz <= 96u, 1))  return 2u;
    if (__builtin_expect(sz <= 128u, 1)) return 3u;
    if (sz <= 192u) return 4u;
    if (sz <= 256u) return 5u;
    return 0u;
}

static inline void hp_obj_free_raw(void *p) {
    hobj *obj = (hobj *)p;
    uint16_t cls = obj->slab_cls;
    if (__builtin_expect(cls >= 1u && cls <= HP_OBJ_FL_CLASSES, 1)) {
        hp_fl_push(&hp_fl.obj_fl[cls - 1u], p, hp_obj_fl_cap[cls - 1u]);
        return;
    }
    free(p);
}

void hp_free_rt(void *p) {
    if (__builtin_expect(!p, 0)) return;
    if (__builtin_expect(hp_gc_deferring_free, 0)) {
        hp_gc_defer_free_push(p);
        return;
    }
    hp_obj_free_raw(p);
}

void *hp_obj_new_fast(size_t sz, int64_t cls_id, hp_drop_fn drop, hp_trace_fn trace) {
    size_t need = sz < sizeof(hobj) ? sizeof(hobj) : sz;
    uint16_t cls = hp_obj_size_class(need);
    void *p;
    if (__builtin_expect(cls != 0u, 1)) {
        p = hp_fl_pop(&hp_fl.obj_fl[cls - 1u], hp_obj_fl_size[cls - 1u]);
        if (need > 44u) {
            memset((char *)p + 44u, 0, need - 44u);
        } else if (need > 40u) {
            memset((char *)p + 40u, 0, need - 40u);
        }
    } else {
        p = hp_alloc(need);
    }
    hobj *obj = (hobj *)p;
    obj->rc = 1u;
    obj->slab_cls = cls;
    obj->gc_slot = 0u;
    obj->drop = drop;
    obj->trace = trace;
    obj->gc = NULL;
    obj->weak_refs = NULL;
    if (__builtin_expect(need >= 44u, 1)) {
        int32_t cid = (int32_t)cls_id;
        memcpy((char *)p + 40u, &cid, sizeof(cid));
    }
    return p;
}

/* Caller MUST hold hp_gc_lock(). Allows on-the-fly registration during
 * HP_GC_GATHER so lazily-registered objects reachable from a suspect root
 * are included in trial-deletion cycle detection. Ephemeral nodes are
 * detached & recycled immediately after the sweep if their object survives. */
static hp_gc_node *hp_gc_register_node_locked(void *ptr, uint32_t *rc, hp_gc_node **slot,
                                              void (*trace)(void *), void (*clear)(void *),
                                              void (*destroy)(void *), bool ephemeral) {
    if (!ptr || !rc || !slot) return NULL;
    if (*slot) return *slot;
    hp_gc_node *node;
    if (hp_gc_free_head) {
        node = hp_gc_free_head;
        hp_gc_free_head = node->next;
        hp_gc_free_count--;
        node->trial = 0;
        node->marked = false;
        node->epoch = 0;
        node->prev = NULL;
    } else {
        node = (hp_gc_node *)calloc(1, sizeof(*node));
        if (!node) return NULL; /* RC still works; cycles may leak under OOM. */
    }
    node->ephemeral = ephemeral;
    node->suspect_idx = -1;
    node->ptr = ptr;
    node->rc = rc;
    node->slot = slot;
    node->trace = trace;
    node->clear = clear;
    node->destroy = destroy;
    node->next = hp_gc_nodes;
    if (hp_gc_nodes) hp_gc_nodes->prev = node;
    hp_gc_nodes = node;
    *slot = node;
    hp_gc_node_count++;
    return node;
}

static void hp_gc_detach_node_locked(hp_gc_node *node) {
    hp_gc_suspect_remove_locked(node);
    if (node->prev) node->prev->next = node->next;
    else if (hp_gc_nodes == node) hp_gc_nodes = node->next;
    if (node->next) node->next->prev = node->prev;
    if (hp_gc_node_count) hp_gc_node_count--;
    if (node->slot && *node->slot == node) *node->slot = NULL;
    if (hp_gc_free_count < HP_GC_NODE_FL_CAP) {
        node->next = hp_gc_free_head;
        hp_gc_free_head = node;
        hp_gc_free_count++;
    } else {
        free(node);
    }
}

void hp_gc_register(void *ptr, uint32_t *rc, hp_gc_node **slot,
                    void (*trace)(void *), void (*clear)(void *),
                    void (*destroy)(void *)) {
    hp_gc_lock();
    if (!hp_gc_collecting) {
        (void)hp_gc_register_node_locked(ptr, rc, slot, trace, clear, destroy, false);
    }
    hp_gc_unlock();
}

static void hp_gc_trace_array(void *raw);
static void hp_gc_trace_closure(void *raw);
static void hp_gc_clear_array(void *raw);
static void hp_gc_clear_closure(void *raw);
static void hp_gc_destroy_array(void *raw);
static void hp_gc_destroy_closure(void *raw);

void hp_gc_visit(hval value) {
    hp_gc_node *node = NULL;
    if (value.tag == HV_ARR && value.u.a) {
        harr *a = value.u.a;
        node = a->gc;
        if (!node && hp_gc_mode == HP_GC_GATHER && a->rc != 0) {
            node = hp_gc_register_node_locked(a, &a->rc, &a->gc,
                hp_gc_trace_array, hp_gc_clear_array, hp_gc_destroy_array, true);
        }
    } else if (value.tag == HV_CLO && value.u.c) {
        hclosure *c = value.u.c;
        node = c->gc;
        if (!node && hp_gc_mode == HP_GC_GATHER && c->rc != 0) {
            node = hp_gc_register_node_locked(c, &c->rc, &c->gc,
                hp_gc_trace_closure, hp_gc_clear_closure, hp_gc_destroy_closure, true);
        }
    } else if (value.tag == HV_OBJ && value.u.p) {
        hobj *o = (hobj *)value.u.p;
        node = o->gc;
        if (!node && hp_gc_mode == HP_GC_GATHER && o->rc != 0) {
            node = hp_gc_register_node_locked(o, &o->rc, &o->gc,
                o->trace, NULL, o->drop ? o->drop : hp_free_rt, true);
        }
    }
    if (!node) return;
    if (hp_gc_mode == HP_GC_GATHER) {
        if (node->epoch == hp_gc_epoch) return;
        node->epoch = hp_gc_epoch;
        if (!hp_gc_work_push(node)) { hp_gc_oom = true; return; }
        if (node->trace) node->trace(node->ptr);
        return;
    }
    if (hp_gc_mode == HP_GC_SUBTRACT) {
        if (node->epoch != hp_gc_epoch) return;
        if (node->trial > 0) node->trial--;
        return;
    }
    if (hp_gc_mode != HP_GC_MARK || node->epoch != hp_gc_epoch) return;
    if (node->marked) return;
    node->marked = true;
    if (node->trace) node->trace(node->ptr);
}

static void hp_gc_trace_array(void *raw) {
    harr *a = (harr *)raw;
    for (size_t i = 0; i < a->len; i++) {
        hp_gc_visit(a->vals[i]);
        if (a->is_map && a->keys) hp_gc_visit(a->keys[i]);
    }
}

static void hp_gc_trace_closure(void *raw) {
    hclosure *c = (hclosure *)raw;
    if (c->trace_env) c->trace_env((char *)c + sizeof(*c));
}

static void hp_gc_destroy_array(void *raw) { hp_arr_free((harr *)raw); }
static void hp_gc_destroy_closure(void *raw) { hpclosure_free((hclosure *)raw); }
static void hp_gc_clear_array(void *raw) {
    harr *a = (harr *)raw;
    for (size_t i = 0; i < a->len; i++) {
        hp_val_rc_dec(a->vals[i]);
        if (a->is_map && a->keys) hp_val_rc_dec(a->keys[i]);
    }
    a->len = 0;
}
static void hp_gc_clear_closure(void *raw) {
    hclosure *c = (hclosure *)raw;
    if (c->drop_env) c->drop_env((char *)c + sizeof(*c));
    c->drop_env = NULL;
}

static size_t hp_gc_collect_batch_locked(hp_gc_node **roots, size_t nroots) {
    if (!nroots || hp_gc_collecting || hp_gc_drop_depth || hp_gc_node_count == 0)
        return 0;
    hp_gc_collecting = true;
    if (++hp_gc_epoch == 0) {
        for (hp_gc_node *it = hp_gc_nodes; it; it = it->next) it->epoch = 0;
        hp_gc_epoch = 1;
    }
    hp_gc_work_len = 0;
    hp_gc_oom = false;
    hp_gc_mode = HP_GC_GATHER;
    for (size_t r = 0; r < nroots && !hp_gc_oom; r++) {
        hp_gc_node *root = roots[r];
        if (!root || !root->slot || *root->slot != root || !root->ptr) continue;
        if (root->epoch == hp_gc_epoch) continue;
        root->epoch = hp_gc_epoch;
        if (!hp_gc_work_push(root)) { hp_gc_oom = true; break; }
        if (root->trace) root->trace(root->ptr);
    }
    if (hp_gc_oom || hp_gc_work_len == 0) {
        hp_gc_mode = HP_GC_IDLE;
        for (size_t i = 0; i < hp_gc_work_len; i++) {
            if (hp_gc_work[i]->ephemeral) hp_gc_detach_node_locked(hp_gc_work[i]);
        }
        for (size_t r = 0; r < nroots; r++) {
            hp_gc_node *root = roots[r];
            if (root && root->ephemeral && root->slot && *root->slot == root) {
                hp_gc_detach_node_locked(root);
            }
        }
        hp_gc_collecting = false;
        return 0;
    }
    for (size_t i = 0; i < hp_gc_work_len; i++) {
        hp_gc_node *node = hp_gc_work[i];
        node->trial = *node->rc == UINT32_MAX ? INT64_MAX : (int64_t)*node->rc;
        node->marked = false;
    }
    hp_gc_mode = HP_GC_SUBTRACT;
    for (size_t i = 0; i < hp_gc_work_len; i++)
        if (hp_gc_work[i]->trace) hp_gc_work[i]->trace(hp_gc_work[i]->ptr);
    hp_gc_mode = HP_GC_MARK;
    for (size_t i = 0; i < hp_gc_work_len; i++) {
        hp_gc_node *node = hp_gc_work[i];
        if (node->trial > 0 || *node->rc == UINT32_MAX) {
            node->marked = true;
            if (node->trace) node->trace(node->ptr);
        }
    }
    hp_gc_mode = HP_GC_IDLE;
    size_t ndead = 0;
    for (size_t i = 0; i < hp_gc_work_len; i++) {
        if (!hp_gc_work[i]->marked) ndead++;
    }
    if (ndead == 0) {
        /* All gathered nodes survived: immediately detach ephemeral nodes so
         * live object graphs (e.g. binary-trees) hold ZERO hp_gc_node memory! */
        for (size_t i = 0; i < hp_gc_work_len; i++) {
            if (hp_gc_work[i]->ephemeral) hp_gc_detach_node_locked(hp_gc_work[i]);
        }
        hp_gc_collecting = false;
        return 0;
    }
    hp_gc_node **dead = (hp_gc_node **)malloc(ndead * sizeof(*dead));
    if (dead) {
        size_t di = 0;
        for (size_t i = 0; i < hp_gc_work_len; i++) {
            hp_gc_node *node = hp_gc_work[i];
            if (!node->marked) dead[di++] = node;
            else if (node->ephemeral) hp_gc_detach_node_locked(node);
        }
        /* Detach every unreachable node, remove from obj suspects, invalidate
         * weak refs on dead objects, and zero rc before any clear/drop runs. */
        for (size_t i = 0; i < ndead; i++) {
            hp_gc_node *node = dead[i];
            hp_gc_suspect_remove_locked(node);
            if (node->prev) node->prev->next = node->next;
            else if (hp_gc_nodes == node) hp_gc_nodes = node->next;
            if (node->next) node->next->prev = node->prev;
            if (hp_gc_node_count) hp_gc_node_count--;
            if (node->slot) *node->slot = NULL;
            *node->rc = 0;
            if (node->destroy != hp_gc_destroy_array &&
                node->destroy != hp_gc_destroy_closure) {
                hobj *o = (hobj *)node->ptr;
                if (o->gc_slot) hp_gc_obj_suspect_remove_locked(o);
                if (o->weak_refs) hp_weak_invalidate(o);
            }
        }
        hp_gc_drop_depth++;
        hp_gc_deferred_len = 0;
        hp_gc_deferring_free = true;
        for (size_t i = 0; i < ndead; i++) {
            if (dead[i]->clear) {
                dead[i]->clear(dead[i]->ptr);
            } else if (dead[i]->destroy) {
                dead[i]->destroy(dead[i]->ptr);
            }
        }
        hp_gc_deferring_free = false;
        for (size_t i = 0; i < ndead; i++) {
            if (dead[i]->clear && dead[i]->destroy) {
                dead[i]->destroy(dead[i]->ptr);
            }
            if (hp_gc_free_count < HP_GC_NODE_FL_CAP) {
                dead[i]->next = hp_gc_free_head;
                hp_gc_free_head = dead[i];
                hp_gc_free_count++;
            } else {
                free(dead[i]);
            }
        }
        for (size_t i = 0; i < hp_gc_deferred_len; i++) {
            hp_obj_free_raw(hp_gc_deferred[i]);
        }
        hp_gc_deferred_len = 0;
        hp_gc_drop_depth--;
        free(dead);
    } else {
        for (size_t i = 0; i < hp_gc_work_len; i++) {
            if (hp_gc_work[i]->ephemeral) hp_gc_detach_node_locked(hp_gc_work[i]);
        }
        ndead = 0;
    }
    hp_gc_collecting = false;
    return ndead;
}

static void hp_gc_collect_suspects_locked(void) {
    if (hp_gc_suspect_len == 0 || hp_gc_collecting || hp_gc_drop_depth) return;
    hp_gc_node *batch[HP_GC_SUSPECT_TRIGGER];
    size_t n = hp_gc_suspect_len;
    for (size_t i = 0; i < n; i++) {
        batch[i] = hp_gc_suspects[i];
        batch[i]->suspect_idx = -1;
    }
    hp_gc_suspect_len = 0;
    (void)hp_gc_collect_batch_locked(batch, n);
}

static void hp_gc_collect_obj_suspects_locked(void) {
    if (hp_gc_obj_suspect_len == 0 || hp_gc_collecting || hp_gc_drop_depth) return;
    size_t n = hp_gc_obj_suspect_len;
    hp_gc_node *stack_roots[HP_GC_OBJ_SUSPECT_MIN];
    hp_gc_node **roots = n <= HP_GC_OBJ_SUSPECT_MIN
        ? stack_roots
        : (hp_gc_node **)malloc(n * sizeof(*roots));
    if (!roots) return;
    size_t nroots = 0;
    for (size_t i = 0; i < n; i++) {
        hobj *o = hp_gc_obj_suspects[i];
        o->gc_slot = 0u;
        if (o->rc == 0 || o->rc == UINT32_MAX) continue;
        hp_gc_node *node = o->gc;
        if (!node && o->trace) {
            node = hp_gc_register_node_locked(o, &o->rc, &o->gc,
                o->trace, NULL, o->drop ? o->drop : hp_free_rt, true);
        }
        if (node) roots[nroots++] = node;
    }
    hp_gc_obj_suspect_len = 0;
    size_t ndead = hp_gc_collect_batch_locked(roots, nroots);
    if (roots != stack_roots) free(roots);
    if (ndead > 0) {
        hp_gc_obj_threshold = HP_GC_OBJ_SUSPECT_MIN;
    } else if (hp_gc_obj_threshold < HP_GC_OBJ_SUSPECT_MAX) {
        hp_gc_obj_threshold *= 2;
        if (hp_gc_obj_threshold > HP_GC_OBJ_SUSPECT_MAX)
            hp_gc_obj_threshold = HP_GC_OBJ_SUSPECT_MAX;
    }
}

/* Caller MUST hold hp_gc_lock(). Buffers every suspect root (Bacon-Rajan
 * purple buffer) and collects the full batch when HP_GC_SUSPECT_TRIGGER
 * distinct suspects accumulate so cyclic objects/closures never leak. */
static inline void hp_gc_candidate(hp_gc_node *root) {
    if (!root || hp_gc_collecting || hp_gc_drop_depth) return;
    if (root->suspect_idx < 0) {
        if (hp_gc_suspect_len < HP_GC_SUSPECT_TRIGGER) {
            root->suspect_idx = (int32_t)hp_gc_suspect_len;
            hp_gc_suspects[hp_gc_suspect_len++] = root;
        }
    }
    if (__builtin_expect(hp_gc_suspect_len >= HP_GC_SUSPECT_TRIGGER, 0)) {
        hp_gc_collect_suspects_locked();
    }
}

void hp_gc_collect_now(void *ptr) {
    hp_gc_lock();
    if (hp_gc_collecting || hp_gc_drop_depth) { hp_gc_unlock(); return; }
    size_t max_n = hp_gc_suspect_len + hp_gc_obj_suspect_len + 1u;
    hp_gc_node *stack_roots[HP_GC_SUSPECT_TRIGGER + HP_GC_OBJ_SUSPECT_MIN + 1u];
    hp_gc_node **roots = max_n <= (sizeof(stack_roots) / sizeof(stack_roots[0]))
        ? stack_roots
        : (hp_gc_node **)malloc(max_n * sizeof(*roots));
    if (!roots) { hp_gc_unlock(); return; }
    size_t n = 0;
    for (size_t i = 0; i < hp_gc_suspect_len; i++) {
        hp_gc_node *nd = hp_gc_suspects[i];
        nd->suspect_idx = -1;
        roots[n++] = nd;
    }
    hp_gc_suspect_len = 0;
    for (size_t i = 0; i < hp_gc_obj_suspect_len; i++) {
        hobj *o = hp_gc_obj_suspects[i];
        o->gc_slot = 0u;
        if (o->rc == 0 || o->rc == UINT32_MAX) continue;
        hp_gc_node *nd = o->gc;
        if (!nd && o->trace) {
            nd = hp_gc_register_node_locked(o, &o->rc, &o->gc,
                o->trace, NULL, o->drop ? o->drop : hp_free_rt, true);
        }
        if (nd) roots[n++] = nd;
    }
    hp_gc_obj_suspect_len = 0;
    if (ptr) {
        hobj *o = (hobj *)ptr;
        hp_gc_node *node = o->gc;
        if (!node && o->trace && o->rc > 0 && o->rc != UINT32_MAX) {
            node = hp_gc_register_node_locked(o, &o->rc, &o->gc,
                o->trace, NULL, o->drop ? o->drop : hp_free_rt, true);
        }
        if (node) roots[n++] = node;
    }
    if (n > 0) (void)hp_gc_collect_batch_locked(roots, n);
    if (roots != stack_roots) free(roots);
    hp_gc_unlock();
}

/* Generic strong object handles use the common generated-object header. */
typedef struct { uint32_t rc; } hp_rc_header;

void hp_rc_inc(void *p) {
    if (__builtin_expect(!p, 0)) return;
    hp_gc_lock();
    hp_rc_header *h = (hp_rc_header *)p;
    hp_rc_retain(&h->rc);
    hp_gc_unlock();
}

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
static void hp_rc_dec_shared_gc_locked(hobj *h) {
    if (hp_gc_collecting || hp_gc_drop_depth) return;
    if (__builtin_expect(h->gc != NULL, 0)) {
        hp_gc_candidate(h->gc);
        return;
    }
    if (!h->trace || h->gc_slot != 0u) return;
    if (hp_gc_obj_suspect_len >= HP_GC_OBJ_SUSPECT_MAX) return;
    if (__builtin_expect(hp_gc_obj_suspect_len == hp_gc_obj_suspect_cap, 0)) {
        size_t cap = hp_gc_obj_suspect_cap ? hp_gc_obj_suspect_cap * 2 : HP_GC_OBJ_SUSPECT_MIN;
        if (cap > HP_GC_OBJ_SUSPECT_MAX) cap = HP_GC_OBJ_SUSPECT_MAX;
        hobj **items = (hobj **)realloc(hp_gc_obj_suspects, cap * sizeof(*items));
        if (!items) return;
        hp_gc_obj_suspects = items;
        hp_gc_obj_suspect_cap = cap;
    }
    hp_gc_obj_suspects[hp_gc_obj_suspect_len] = h;
    h->gc_slot = (uint16_t)(++hp_gc_obj_suspect_len);
    if (__builtin_expect(hp_gc_obj_suspect_len >= hp_gc_obj_threshold, 0)) {
        hp_gc_collect_obj_suspects_locked();
    }
}

static inline void hp_obj_destroy_zero_rc(hobj *h) {
    if (__builtin_expect(h->gc_slot != 0u, 0)) hp_gc_obj_suspect_remove_locked(h);
    if (__builtin_expect(h->gc != NULL, 0)) hp_gc_unregister(&h->gc);
    hp_gc_drop_depth++;
    if (__builtin_expect(h->weak_refs != NULL, 0)) hp_weak_invalidate(h);
    if (__builtin_expect(h->drop != NULL, 1)) h->drop(h);
    else hp_free_rt(h);
    hp_gc_drop_depth--;
}

void hp_rc_dec(void *p) {
    if (__builtin_expect(!p, 0)) return;
    hp_gc_lock();
    hobj *h = (hobj *)p;
    uint32_t old = hp_rc_release(&h->rc);
    if (__builtin_expect(old == 0 || old == UINT32_MAX, 0)) { hp_gc_unlock(); return; }
    if (__builtin_expect(old == 1, 1)) {
        hp_obj_destroy_zero_rc(h);
    } else {
        hp_rc_dec_shared_gc_locked(h);
    }
    hp_gc_unlock();
}

#define HP_VAL_TMP 48
static char *hp_int_digits(int64_t v, char *end);
static const char *hp_val_bytes(hval v, char *tmp, size_t *len);

/* Optional output-buffering hook installed by ob_start() (hphp_php_core.c). */
bool (*hp_ob_hook)(const char *data, size_t len) = NULL;

/* last byte the current echo statement wrote (0 = nothing yet) */
static _Thread_local int hp_echo_last = 0;

void hp_echo(hval v) {
    char tmp[HP_VAL_TMP];
    size_t n;
    const char *p = hp_val_bytes(v, tmp, &n);
    if (__builtin_expect(hp_ob_hook != NULL, 0) && hp_ob_hook(p, n)) {
        if (n) hp_echo_last = (unsigned char)p[n - 1];
        return;
    }
    fwrite(p, 1, n, stdout);
    if (n) hp_echo_last = (unsigned char)p[n - 1];
}

/* An echo statement ends its line - unless what it printed already ends
 * with "\n" (PHP-style `echo "done\n";`), so ported code prints one line,
 * not two. `echo "";` still prints an empty line. */
void hp_echo_newline(void) {
    if (hp_echo_last != '\n') {
        if (__builtin_expect(hp_ob_hook != NULL, 0) && hp_ob_hook("\n", 1)) {
            hp_echo_last = 0;
            return;
        }
        fputc('\n', stdout);
    }
    hp_echo_last = 0;
}

/* ---------------- string builder ---------------- */
void hbuf_init(Buf *b) { b->data = NULL; b->len = b->cap = 0; }

static void hbuf_grow(Buf *b, size_t need) {
    if (b->len + need + 1 <= b->cap) return;
    size_t ncap = b->cap ? b->cap : 64;
    while (ncap < b->len + need + 1) ncap *= 2;
    b->data = realloc(b->data, ncap);
    if (!b->data) { fprintf(stderr, "Fatal error: out of memory\n"); exit(255); }
    b->cap = ncap;
}

void hbuf_putc(Buf *b, char c) { hbuf_grow(b, 1); b->data[b->len++] = c; b->data[b->len] = 0; }

/* hbuf_write itself is inline in hphp_rt.h; this is its growth path. */
void hbuf_grow_slow(Buf *b, size_t need) { hbuf_grow(b, need); }

void hbuf_puts(Buf *b, const char *s) { hbuf_write(b, s, strlen(s)); }

void hbuf_printf(Buf *b, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n > 0) {
        hbuf_grow(b, (size_t)n);
        vsnprintf(b->data + b->len, (size_t)n + 1, fmt, ap2);
        b->len += (size_t)n;
    }
    va_end(ap2);
}

char *hbuf_take(Buf *b) {
    if (!b->data) { b->data = malloc(1); b->data[0] = 0; }
    char *out = b->data;
    b->data = NULL;
    b->len = b->cap = 0;
    return out;
}

/* ---------------- strings ---------------- */
static struct {
    size_t len;
    size_t cap;
    atomic_uint hash;
    uint32_t rc;
    char data[1];
} hp_empty_str_obj = { 0, 0, 2166136261u, UINT32_MAX, { 0 } };

static inline hstr *hp_str_alloc_raw(size_t len) {
    hstr *s;
    size_t cap;
    if (__builtin_expect(len < HP_STR_CAP_S, 1)) {
        s = (hstr *)hp_fl_pop(&hp_fl.str_s_fl, sizeof(hstr) + HP_STR_CAP_S);
        cap = HP_STR_CAP_S;
    } else if (len < HP_STR_CAP_M) {
        s = (hstr *)hp_fl_pop(&hp_fl.str_m_fl, sizeof(hstr) + HP_STR_CAP_M);
        cap = HP_STR_CAP_M;
    } else {
        cap = len + 1;
        s = (hstr *)hp_malloc_oom(sizeof(hstr) + cap);
    }
    s->len = len;
    s->cap = cap;
    atomic_init(&s->hash, 0);
    s->rc = 1;
    return s;
}

HP_ALWAYS_INLINE hstr *hp_str_new_inline(const char *bytes, size_t len) {
    hstr *s = hp_str_alloc_raw(len);
    if (bytes && len) hbuf_copy(s->data, bytes, len);
    s->data[len] = 0;
    return s;
}

hstr *hp_str_new(const char *bytes, size_t len) {
    return hp_str_new_inline(bytes, len);
}

/* Interned literals: an open-addressing hash set keyed by the bytes. It used
 * to be a linked list searched with strcmp, so every runtime hp_str_lit("")
 * (empty results, null-to-string, ...) scanned all of a program's literals. */
static hstr **hp_lit_tab;
static size_t hp_lit_cap, hp_lit_len;
static atomic_flag hp_literals_lock = ATOMIC_FLAG_INIT;

static uint64_t hp_lit_hash(const char *p, size_t n) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) { h ^= (unsigned char)p[i]; h *= 1099511628211ULL; }
    return h;
}

static void hp_lit_grow(void) {
    size_t ncap = hp_lit_cap ? hp_lit_cap * 2 : 1024;
    hstr **nt = calloc(ncap, sizeof *nt);
    if (!nt) { fputs("hphp: out of memory\n", stderr); exit(1); }
    for (size_t i = 0; i < hp_lit_cap; i++) {
        hstr *v = hp_lit_tab[i];
        if (!v) continue;
        size_t j = (size_t)hp_lit_hash(v->data, v->len) & (ncap - 1);
        while (nt[j]) j = (j + 1) & (ncap - 1);
        nt[j] = v;
    }
    free(hp_lit_tab);
    hp_lit_tab = nt;
    hp_lit_cap = ncap;
}

hstr *hp_str_lit(const char *cstr) {
    if (!cstr || !cstr[0]) return (hstr *)&hp_empty_str_obj;
    size_t n = strlen(cstr);
    uint64_t h = hp_lit_hash(cstr, n);
    while (atomic_flag_test_and_set_explicit(&hp_literals_lock, memory_order_acquire)) { }
    if (hp_lit_len * 2 >= hp_lit_cap) hp_lit_grow();
    size_t j = (size_t)h & (hp_lit_cap - 1);
    for (;;) {
        hstr *v = hp_lit_tab[j];
        if (!v) break;
        if (v->len == n && memcmp(v->data, cstr, n) == 0) {
            atomic_flag_clear_explicit(&hp_literals_lock, memory_order_release);
            return v;
        }
        j = (j + 1) & (hp_lit_cap - 1);
    }
    hstr *v = hp_str_new(cstr, n);
    v->rc = UINT32_MAX; /* literal pool owns these for process lifetime */
    hp_lit_tab[j] = v;
    hp_lit_len++;
    atomic_flag_clear_explicit(&hp_literals_lock, memory_order_release);
    return v;
}

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
hstr *hp_str_lit_site_slow(_Atomic(hstr *) *slot, const char *cstr) {
    hstr *created = hp_str_lit(cstr);
    hstr *expected = NULL;
    if (atomic_compare_exchange_strong_explicit(slot, &expected, created,
            memory_order_release, memory_order_acquire)) return created;
    return expected;
}

hstr *hp_str_cstr(const char *cstr) {
    if (!cstr) cstr = "";
    return hp_str_new(cstr, strlen(cstr));
}

hstr *hp_str_copy(hstr *s) {
    return hp_str_new(s ? s->data : "", s ? s->len : 0);
}

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
static void hp_str_free_slow(hstr *s) {
    if (s->cap == HP_STR_CAP_M) {
        hp_fl_push(&hp_fl.str_m_fl, s, HP_FL_CAP_STR_M);
        return;
    }
    free(s);
}

HP_ALWAYS_INLINE void hp_str_free_inline(hstr *s) {
    if (!s || s->rc == UINT32_MAX) return;
    hp_mru_invalidate_str(s);
    if (__builtin_expect(s->cap == HP_STR_CAP_S, 1)) {
        hp_fl_push(&hp_fl.str_s_fl, s, HP_FL_CAP_STR_S);
        return;
    }
    hp_str_free_slow(s);
}

void hp_str_free(hstr *s) {
    hp_str_free_inline(s);
}

HP_ALWAYS_INLINE uint32_t hp_str_hash_inline(hstr *s) {
    if (__builtin_expect(!s, 0)) return 0;
    uint32_t cached = atomic_load_explicit(&s->hash, memory_order_relaxed);
    if (__builtin_expect(cached != 0, 1)) return cached;
    uint32_t h = 2166136261u;
    const unsigned char *p = (const unsigned char *)s->data;
    size_t n = s->len;
    for (size_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    if (!h) h = 1;
    atomic_store_explicit(&s->hash, h, memory_order_relaxed);
    return h;
}

uint32_t hp_str_hash(hstr *s) {
    return hp_str_hash_inline(s);
}

int hp_argc_global = 0;
harr *hp_saved_argv = NULL;

harr *hp_argv_from_c(int argc, char **argv) {
    harr *out = hp_arr_new();
    for (int i = 0; i < argc; i++)
        hp_arr_push(out, hp_of_str(hp_str_new(argv[i] ? argv[i] : "",
                                              strlen(argv[i] ? argv[i] : ""))));
    hp_argc_global = argc;
    hp_saved_argv = out;
    return out;
}

int64_t hp_rand(void) {
    static bool seeded = false;
    if (!seeded) { srand((unsigned)time(NULL)); seeded = true; }
    return (int64_t)rand();
}

int64_t hp_rand_range(int64_t min, int64_t max) {
    if (max < min) { int64_t t = min; min = max; max = t; }
    static bool seeded2 = false;
    if (!seeded2) { srand((unsigned)time(NULL)); seeded2 = true; }
    if (max == min) return min;
    return min + (int64_t)rand() % (max - min + 1);
}

double hp_mt_rand(void) {
    static bool seeded3 = false;
    if (!seeded3) { srand((unsigned)time(NULL)); seeded3 = true; }
    return (double)rand() / (double)RAND_MAX;
}

HP_ALWAYS_INLINE bool hp_str_bytes_eq(const char *a, const char *b, size_t n) {
    if (__builtin_expect(n <= 16, 1)) {
        if (n >= 8) {
            uint64_t a0, b0, a1, b1;
            memcpy(&a0, a, 8); memcpy(&b0, b, 8);
            memcpy(&a1, a + n - 8, 8); memcpy(&b1, b + n - 8, 8);
            return ((a0 ^ b0) | (a1 ^ b1)) == 0;
        }
        if (n >= 4) {
            uint32_t a0, b0, a1, b1;
            memcpy(&a0, a, 4); memcpy(&b0, b, 4);
            memcpy(&a1, a + n - 4, 4); memcpy(&b1, b + n - 4, 4);
            return ((a0 ^ b0) | (a1 ^ b1)) == 0;
        }
        if (n == 0) return true;
        if (a[0] != b[0]) return false;
        if (n == 1) return true;
        if (a[n - 1] != b[n - 1]) return false;
        return n == 2 || a[1] == b[1];
    }
    uint64_t a0, b0;
    memcpy(&a0, a, 8); memcpy(&b0, b, 8);
    if (a0 != b0) return false;
    return memcmp(a + 8, b + 8, n - 8) == 0;
}

HP_ALWAYS_INLINE bool hp_str_eq_inline(hstr *a, hstr *b) {
    if (a == b) return true;
    if (!a || !b || a->len != b->len) return false;
    uint32_t ha = atomic_load_explicit(&a->hash, memory_order_relaxed);
    uint32_t hb = atomic_load_explicit(&b->hash, memory_order_relaxed);
    if (ha && hb && ha != hb) return false;
    return hp_str_bytes_eq(a->data, b->data, a->len);
}

bool hp_str_eq(hstr *a, hstr *b) {
    return hp_str_eq_inline(a, b);
}

int hp_str_cmp(hstr *a, hstr *b) {
    if (!a) a = hp_str_lit("");
    if (!b) b = hp_str_lit("");
    size_t n = a->len < b->len ? a->len : b->len;
    int r = memcmp(a->data, b->data, n);
    if (r) return r;
    return a->len < b->len ? -1 : (a->len > b->len ? 1 : 0);
}

hstr *hp_str_concat2(hstr *a, hstr *b) {
    if (!a) a = hp_str_lit("");
    if (!b) b = hp_str_lit("");
    size_t len = a->len + b->len;
    /* Builder optimization: if the left string is uniquely owned, has
     * spare capacity and enough room for the right side, append in place.
     * This makes "$s .= "x";" loops amortized O(n) like PHP/rope builds. */
    if (hp_rc_count(&a->rc) == 1 && a->cap > a->len && len < a->cap) {
        hp_mru_invalidate_str(a);
        memcpy(a->data + a->len, b->data, b->len);
        a->len = len;
        a->data[len] = 0;
        a->hash = 0;
        return a;
    }
    /* grow geometrically so repeated .= reuses the in-place path */
    size_t cap = len + 1;
    if (hp_rc_count(&a->rc) == 1) {
        cap = len * 2 + 16;
    }
    hstr *s;
    if (cap <= HP_STR_CAP_S) {
        s = (hstr *)hp_fl_pop(&hp_fl.str_s_fl, sizeof(hstr) + HP_STR_CAP_S);
        cap = HP_STR_CAP_S;
    } else if (cap <= HP_STR_CAP_M) {
        s = (hstr *)hp_fl_pop(&hp_fl.str_m_fl, sizeof(hstr) + HP_STR_CAP_M);
        cap = HP_STR_CAP_M;
    } else {
        s = (hstr *)hp_malloc_oom(sizeof(hstr) + cap);
    }
    s->len = len;
    s->cap = cap;
    atomic_init(&s->hash, 0);
    s->rc = 1;
    memcpy(s->data, a->data, a->len);
    memcpy(s->data + a->len, b->data, b->len);
    s->data[len] = 0;
    return s;
}

/* hval-level concat: PHP '.' operator on two values of any kind. */
hstr *hp_str_concat_v(hval a, hval b) {
    return hp_str_join_v(a, b);
}

/* PHP `.` on two values: the result is a NEW string.
 *
 * hp_str_concat2 appends in place when its left operand is uniquely owned,
 * which is the right thing for a builder nobody else can see - but a
 * variable holding the left operand is exactly the case where "uniquely
 * owned" is a lie, because the variable is still there afterwards. Codegen
 * emits this one for `.`, so `$b = $a . "x"` leaves $a alone; `$a .= "x"`
 * goes through hp_str_append_v, where overwriting $a is the point. */
/* The bytes of v as PHP would print them, for concatenation. Numbers are
 * formatted into tmp (HP_VAL_TMP bytes) instead of a new string: the string
 * hp_val_to_str makes for an int or float was never released by the concat
 * helpers, so every `"x" . $n` leaked one allocation. */
static const char *hp_val_bytes(hval v, char *tmp, size_t *len) {
    switch (v.tag) {
    case HV_INT: {
        char *p = hp_int_digits(v.u.i, tmp + HP_VAL_TMP);
        *len = (size_t)(tmp + HP_VAL_TMP - p);
        return p;
    }
    case HV_FLOAT: {
        double f = v.u.f;
        int n;
        if (f == (double)(long long)f && fabs(f) < 1e15)
            n = snprintf(tmp, HP_VAL_TMP, "%lld", (long long)f);
        else
            n = snprintf(tmp, HP_VAL_TMP, "%.14g", f);
        *len = n > 0 ? (size_t)n : 0;
        return tmp;
    }
    case HV_BOOL:
        *len = v.u.b ? 1 : 0;
        return "1";
    default: {
        hstr *s = hp_val_to_str(v);   /* an existing string or a literal */
        if (!s) { *len = 0; return ""; }
        *len = s->len;
        return s->data;
    }
    }
}

hstr *hp_str_join_v(hval a, hval b) {
    char lt[HP_VAL_TMP], rt[HP_VAL_TMP];
    size_t ln, rn;
    const char *l = hp_val_bytes(a, lt, &ln);
    const char *r = hp_val_bytes(b, rt, &rn);
    size_t len = ln + rn;
    hstr *s = hp_str_alloc_raw(len);
    hbuf_copy(s->data, l, ln);
    hbuf_copy(s->data + ln, r, rn);
    s->data[len] = 0;
    return s;
}

/* `$s .= x` writes a new string into the target slot. Runtime string
 * reference counts are not maintained yet, so mutating the old buffer in
 * place could also change another variable that still points to it. */
hstr *hp_str_append_v(hval a, hval b) {
    return hp_str_join_v(a, b);
}/* Concat over an hval array — avoids struct varargs (Win64 ABI pitfalls). */
hstr *hp_str_concat_n(int n, const hval *vals) {
    if (n <= 0 || !vals) return hp_str_lit("");
    /* one block: the part pointers, their lengths, and number scratch */
    size_t each = sizeof(const char *) + sizeof(size_t) + HP_VAL_TMP;
    char *blk = malloc((size_t)n * each);
    if (!blk) return hp_str_lit("");
    const char **ptr = (const char **)(void *)blk;
    size_t *lens = (size_t *)(void *)(blk + (size_t)n * sizeof(const char *));
    char *tmp = blk + (size_t)n * (sizeof(const char *) + sizeof(size_t));
    size_t len = 0;
    for (int i = 0; i < n; i++) {
        ptr[i] = hp_val_bytes(vals[i], tmp + (size_t)i * HP_VAL_TMP, &lens[i]);
        if (lens[i] > SIZE_MAX - len) {
            free(blk);
            return hp_str_lit("");
        }
        len += lens[i];
    }
    hstr *s = hp_str_alloc_raw(len);
    size_t off = 0;
    for (int i = 0; i < n; i++) {
        hbuf_copy(s->data + off, ptr[i], lens[i]);
        off += lens[i];
    }
    s->data[len] = 0;
    free(blk);
    return s;
}

static int64_t norm_index(int64_t i, size_t len) {
    if (i < 0) i += (int64_t)len;
    if (i < 0) return 0;
    if ((size_t)i > len) return (int64_t)len;
    return i;
}

hstr *hp_str_slice(hstr *s, int64_t start, int64_t end) {
    if (__builtin_expect(!s, 0)) return hp_null_str();
    size_t slen = s->len;
    if (__builtin_expect(start < 0, 0)) {
        start += (int64_t)slen;
        if (start < 0) start = 0;
    } else if (__builtin_expect((size_t)start > slen, 0)) {
        start = (int64_t)slen;
    }
    if (__builtin_expect(end < 0, 0)) end += (int64_t)slen;
    if (__builtin_expect(end < 0 || (size_t)end > slen, 0)) end = (int64_t)slen;
    if (__builtin_expect(end <= start, 0)) return hp_null_str();
    return hp_str_new_inline(s->data + start, (size_t)(end - start));
}

/* One shared, never-freed string per byte value: `$s[$i]` in a parser loop
 * then allocates nothing. Immortal (rc UINT32_MAX), so callers may release
 * it like any owned result. */
static _Atomic(hstr *) hp_byte_strs[256];
hstr *hp_str_char_at(hstr *s, int64_t idx) {
    if (!s || idx < 0 || (uint64_t)idx >= (uint64_t)s->len)
        hp_throw_str("String index out of bounds");
    unsigned char c = (unsigned char)s->data[idx];
    hstr *b = atomic_load_explicit(&hp_byte_strs[c], memory_order_acquire);
    if (b) return b;
    b = hp_str_new(s->data + idx, 1);
    b->rc = UINT32_MAX;
    hstr *expected = NULL;
    if (!atomic_compare_exchange_strong_explicit(&hp_byte_strs[c], &expected, b,
                                                 memory_order_acq_rel, memory_order_acquire)) {
        free(b);            /* another thread installed it first */
        b = expected;
    }
    return b;
}

int64_t hp_str_len(hstr *s) { return s ? (int64_t)s->len : 0; }

int64_t hp_str_index(hstr *hay, hstr *needle) {
    if (!hay || !needle || needle->len > hay->len) return -1;
    if (needle->len == 0) return 0;
    const char *base = hay->data;
    const char *p = base;
    const char *end = base + (hay->len - needle->len) + 1;
    unsigned char first = (unsigned char)needle->data[0];
    if (needle->len == 1) {
        const char *q = (const char *)memchr(base, first, hay->len);
        return q ? (int64_t)(q - base) : -1;
    }
    while (p < end) {
        const char *q = (const char *)memchr(p, first, (size_t)(end - p));
        if (!q) return -1;
        if (memcmp(q + 1, needle->data + 1, needle->len - 1) == 0)
            return (int64_t)(q - base);
        p = q + 1;
    }
    return -1;
}

/* Numbers become fresh strings. They used to go through hp_str_lit, which
 * interned every distinct value for the process lifetime in a linked list
 * searched with strcmp: O(distinct numbers) per conversion and unbounded
 * memory (a server turning 280k user ids into strings spent most of its CPU
 * there). Small non-negative ints share immortal strings. */
#define HP_SMALL_INT_STRS 256
static _Atomic(hstr *) hp_small_int_strs[HP_SMALL_INT_STRS];

static const char hp_digits200[200] =
    "0001020304050607080910111213141516171819"
    "2021222324252627282930313233343536373839"
    "4041424344454647484950515253545556575859"
    "6061626364656667686970717273747576777879"
    "8081828384858687888990919293949596979899";

/* Decimal digits of v, written backwards from end; returns the start. No
 * snprintf: this runs for every number concatenated into a string. */
static char *hp_int_digits(int64_t v, char *end) {
    uint64_t u = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;
    char *p = end;
    while (u >= 100) {
        uint64_t q = u / 100;
        size_t r = (size_t)(u - q * 100) * 2;
        u = q;
        p -= 2;
        p[0] = hp_digits200[r];
        p[1] = hp_digits200[r + 1];
    }
    if (u >= 10) {
        size_t r = (size_t)u * 2;
        p -= 2;
        p[0] = hp_digits200[r];
        p[1] = hp_digits200[r + 1];
    } else {
        *--p = (char)('0' + u);
    }
    if (v < 0) *--p = '-';
    return p;
}

hstr *hp_str_from_int(int64_t v) {
    if (v >= 0 && v < HP_SMALL_INT_STRS) {
        hstr *s = atomic_load_explicit(&hp_small_int_strs[v], memory_order_acquire);
        if (s) return s;
        char sbuf[8];
        char *sp = hp_int_digits(v, sbuf + sizeof sbuf - 1);
        sbuf[sizeof sbuf - 1] = 0;
        s = hp_str_lit(sp);
        atomic_store_explicit(&hp_small_int_strs[v], s, memory_order_release);
        return s;
    }
    char buf[24];
    char *p = hp_int_digits(v, buf + sizeof buf);
    return hp_str_new(p, (size_t)(buf + sizeof buf - p));
}

hstr *hp_str_from_double(double v) {
    char buf[64];
    if (v == (double)(long long)v && fabs(v) < 1e15)
        snprintf(buf, sizeof buf, "%lld", (long long)v);
    else
        snprintf(buf, sizeof buf, "%.14g", v);
    return hp_str_new(buf, strlen(buf));
}

hstr *hp_str_from_bool(bool b) { return hp_str_lit(b ? "1" : ""); }

int64_t hp_str_to_int(hstr *s) {
    if (__builtin_expect(!s || s->len == 0, 0)) return 0;
    const char *p = s->data;
    while (*p == ' ' || (unsigned char)(*p - '\t') <= 4u) p++;
    bool neg = false;
    if (*p == '-') { neg = true; p++; }
    else if (*p == '+') { p++; }
    while (*p == '0') p++;
    uint64_t acc = 0;
    int digits = 0;
    while ((unsigned char)(*p - '0') <= 9u) {
        if (__builtin_expect(digits == 18, 0))
            return (int64_t)strtoll(s->data, NULL, 10);
        acc = acc * 10u + (uint64_t)(*p - '0');
        digits++;
        p++;
    }
    return neg ? -(int64_t)acc : (int64_t)acc;
}

/* ---------- i128 ---------- */
hstr *hp_i128_to_str(hp_i128 v) {
    char buf[48];
    char *p = buf + sizeof buf;
    hp_u128 u;
    bool neg = v < 0;
    /* -(v + 1) + 1 is safe even for the minimum value, whose negation is
     * not representable */
    u = neg ? (hp_u128)(-(v + 1)) + 1u : (hp_u128)v;
    do {
        *--p = (char)('0' + (int)(u % 10u));
        u /= 10u;
    } while (u);
    if (neg) *--p = '-';
    return hp_str_new(p, (size_t)(buf + sizeof buf - p));
}

hp_i128 hp_str_to_i128(hstr *s) {
    if (!s) return 0;
    const char *p = s->data;
    size_t n = s->len, i = 0;
    bool neg = false;
    hp_u128 u = 0;
    while (i < n && isspace((unsigned char)p[i])) i++;
    if (i < n && (p[i] == '+' || p[i] == '-')) {
        neg = p[i] == '-';
        i++;
    }
    for (; i < n && isdigit((unsigned char)p[i]); i++)
        u = u * 10u + (hp_u128)(p[i] - '0');
    return hp_i128_from_u(neg ? (hp_u128)0 - u : u);
}

hval hp_of_i128_str(hp_i128 v) {
    return hp_of_str(hp_i128_to_str(v));
}

hp_i128 hp_i128_pow(hp_i128 a, hp_i128 b) {
    if (b < 0) return 0;   /* integer pow truncates a negative exponent to 0 */
    hp_u128 r = 1, base = (hp_u128)a;
    while (b) {
        if (b & 1) r *= base;
        base *= base;
        b >>= 1;
    }
    return hp_i128_from_u(r);
}

hval hp_i128_var_dump(hp_i128 v) {
    hstr *s = hp_i128_to_str(v);
    printf("int(%.*s)\n", (int)s->len, s->data);
    hp_str_free(s);
    return hp_of_int(0);
}

hstr *hp_i128_print_r(hp_i128 v) {
    hstr *s = hp_i128_to_str(v);
    if (!(__builtin_expect(hp_ob_hook != NULL, 0) && hp_ob_hook(s->data, s->len)))
        fwrite(s->data, 1, s->len, stdout);
    return s;
}

static const double hp_pow10_exact[23] = {
    1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
    1e8,  1e9,  1e10, 1e11, 1e12, 1e13, 1e14, 1e15,
    1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22
};

#define HP_T10(b) \
    ((b)+0)/10.0, ((b)+1)/10.0, ((b)+2)/10.0, ((b)+3)/10.0, ((b)+4)/10.0, \
    ((b)+5)/10.0, ((b)+6)/10.0, ((b)+7)/10.0, ((b)+8)/10.0, ((b)+9)/10.0
#define HP_T100(b) \
    HP_T10((b)+0),  HP_T10((b)+10), HP_T10((b)+20), HP_T10((b)+30), HP_T10((b)+40), \
    HP_T10((b)+50), HP_T10((b)+60), HP_T10((b)+70), HP_T10((b)+80), HP_T10((b)+90)
static const double hp_tenths_1000[1000] = {
    HP_T100(0),   HP_T100(100), HP_T100(200), HP_T100(300), HP_T100(400),
    HP_T100(500), HP_T100(600), HP_T100(700), HP_T100(800), HP_T100(900)
};
static const double hp_sign_xor[2] = { 0.0, -0.0 };

HP_ALWAYS_INLINE double hp_apply_sign(double val, uint64_t neg) {
#ifdef HP_HAVE_SSE2
    return _mm_cvtsd_f64(_mm_xor_pd(_mm_set_sd(val), _mm_load_sd(&hp_sign_xor[neg])));
#else
    return neg ? -val : val;
#endif
}

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
static double hp_str_to_double_slow(hstr *s) {
    const char *p = s->data;
    while (*p == ' ' || (unsigned char)(*p - '\t') <= 4u) p++;
    bool neg = false;
    if (*p == '-') { neg = true; p++; }
    else if (*p == '+') { p++; }
    uint64_t mant = 0;
    int sig_digits = 0;
    bool saw_digit = false;
    unsigned char d;
    while ((d = (unsigned char)(*p - '0')) <= 9u) {
        saw_digit = true;
        if (mant != 0 || d != 0) {
            if (__builtin_expect(sig_digits == 15, 0))
                return strtod(s->data, NULL);
            mant = mant * 10u + d;
            sig_digits++;
        }
        p++;
    }
    int frac = 0;
    if (*p == '.') {
        p++;
        while ((d = (unsigned char)(*p - '0')) <= 9u) {
            saw_digit = true;
            if (__builtin_expect(frac == 22, 0))
                return strtod(s->data, NULL);
            if (mant != 0 || d != 0) {
                if (__builtin_expect(sig_digits == 15, 0))
                    return strtod(s->data, NULL);
                mant = mant * 10u + d;
                sig_digits++;
            }
            frac++;
            p++;
        }
    }
    char c = *p;
    if (__builtin_expect(!saw_digit || c == 'e' || c == 'E' || c == 'x' || c == 'X', 0))
        return strtod(s->data, NULL);
    /* Clinger fast path: mant < 2^53 and 10^frac <= 10^22 are both exact in
     * IEEE-754 binary64, so one division is guaranteed bit-exact with strtod. */
    double val = (double)mant;
    if (frac) val /= hp_pow10_exact[frac];
    return neg ? -val : val;
}

HP_ALWAYS_INLINE double hp_str_to_double_inline(hstr *s) {
    if (__builtin_expect(!s || s->len == 0, 0)) return 0.0;
    size_t slen = s->len;
    const char *p = s->data;
    if (__builtin_expect(slen <= 15u, 1)) {
        char c0 = *p;
        if (__builtin_expect(c0 == ' ' || (unsigned char)(c0 - '\t') <= 4u, 0))
            return hp_str_to_double_slow(s);
        uint64_t neg = (uint64_t)(c0 == '-');
        p += neg;
        size_t rem = slen - (size_t)neg;
        /* Zero-loop, zero-divsd branchless fast path for [-]d.d and [-]dd.d:
         * exact compile-time IEEE-754 tenths table + 1 xorpd sign apply (~5 cycles!). */
        if (__builtin_expect(rem >= 3u && rem <= 4u && p[rem - 2u] == '.', 1)) {
            unsigned d0 = (unsigned)(unsigned char)(p[0] - '0');
            unsigned d1 = (unsigned)(unsigned char)(p[rem - 3u] - '0');
            unsigned df = (unsigned)(unsigned char)(p[rem - 1u] - '0');
            if (__builtin_expect(d0 <= 9u && d1 <= 9u && df <= 9u, 1)) {
                unsigned hi = (rem == 4u) ? (d0 * 10u + d1) : d0;
                double val = hp_tenths_1000[hi * 10u + df];
                return hp_apply_sign(val, neg);
            }
        }
        if (__builtin_expect(!neg && c0 == '+', 0)) p++;
        const char *start = p;
        int64_t mant = 0;
        unsigned char d;
        while ((d = (unsigned char)(*p - '0')) <= 9u) {
            mant = mant * 10 + (int64_t)d;
            p++;
        }
        int frac = 0;
        if (*p == '.') {
            p++;
            const char *fstart = p;
            while ((d = (unsigned char)(*p - '0')) <= 9u) {
                mant = mant * 10 + (int64_t)d;
                p++;
            }
            frac = (int)(p - fstart);
            if (__builtin_expect(p == start + 1, 0))
                return hp_str_to_double_slow(s);
        } else if (__builtin_expect(p == start, 0)) {
            return hp_str_to_double_slow(s);
        }
        char c = *p;
        if (__builtin_expect(c == 'e' || c == 'E' || c == 'x' || c == 'X', 0))
            return hp_str_to_double_slow(s);
        double val = (double)mant;
        if (frac) val /= hp_pow10_exact[frac];
        return hp_apply_sign(val, neg);
    }
    return hp_str_to_double_slow(s);
}

double hp_str_to_double(hstr *s) {
    return hp_str_to_double_inline(s);
}

/* PHP's is_numeric(): optional surrounding whitespace, optional sign, digits
 * with an optional decimal point and exponent. Used to decide whether '+' on
 * a string is arithmetic ("1" + "2" = 3) or our friendly concatenation. */
bool hp_str_is_numeric(hstr *s) {
    if (!s || s->len == 0) return false;
    const char *p = s->data;
    size_t n = s->len, i = 0;
    while (i < n && isspace((unsigned char)p[i])) i++;
    if (i < n && (p[i] == '+' || p[i] == '-')) i++;
    bool digits = false;
    while (i < n && isdigit((unsigned char)p[i])) { i++; digits = true; }
    if (i < n && p[i] == '.') {
        i++;
        while (i < n && isdigit((unsigned char)p[i])) { i++; digits = true; }
    }
    if (!digits) return false;
    if (i < n && (p[i] == 'e' || p[i] == 'E')) {
        size_t save = i;
        i++;
        if (i < n && (p[i] == '+' || p[i] == '-')) i++;
        bool exp_digits = false;
        while (i < n && isdigit((unsigned char)p[i])) { i++; exp_digits = true; }
        if (!exp_digits) i = save;
    }
    while (i < n && isspace((unsigned char)p[i])) i++;
    return i == n;
}

hstr *hp_str_toupper(hstr *s) {
    if (!s) return hp_str_lit("");
    hstr *r = hp_str_copy(s);
    for (size_t i = 0; i < r->len; i++) r->data[i] = (char)toupper((unsigned char)r->data[i]);
    return r;
}

hstr *hp_str_tolower(hstr *s) {
    if (!s) return hp_str_lit("");
    hstr *r = hp_str_copy(s);
    for (size_t i = 0; i < r->len; i++) r->data[i] = (char)tolower((unsigned char)r->data[i]);
    return r;
}

hstr *hp_str_repeat(hstr *s, int64_t n) {
    if (!s || n <= 0) return hp_str_lit("");
    size_t len = s->len * (size_t)n;
    hstr *r = hp_str_alloc_raw(len);
    for (int64_t i = 0; i < n; i++) memcpy(r->data + i * s->len, s->data, s->len);
    r->data[len] = 0;
    return r;
}

hstr *hp_str_replace(hstr *subject, hstr *search, hstr *replace) {
    if (!subject) return hp_str_lit("");
    if (!search || search->len == 0) return hp_str_copy(subject);
    if (!replace) replace = hp_str_lit("");
    hstr *out = hp_str_lit("");
    size_t i = 0;
    while (i < subject->len) {
        if (i + search->len <= subject->len &&
            memcmp(subject->data + i, search->data, search->len) == 0) {
            out = hp_str_concat2(out, replace);
            i += search->len;
        } else {
            out = hp_str_concat2(out, hp_str_new(subject->data + i, 1));
            i++;
        }
    }
    return out;
}

static bool is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\0' || c == '\v' || c == '\f';
}

hstr *hp_str_trim(hstr *s) {
    if (!s) return hp_str_lit("");
    size_t a = 0, b = s->len;
    while (a < b && is_ws(s->data[a])) a++;
    while (b > a && is_ws(s->data[b - 1])) b--;
    return hp_str_new(s->data + a, b - a);
}

hstr *hp_str_reverse(hstr *s) {
    if (!s) return hp_str_lit("");
    hstr *r = hp_str_copy(s);
    for (size_t i = 0; i < r->len / 2; i++) {
        char t = r->data[i];
        r->data[i] = r->data[r->len - 1 - i];
        r->data[r->len - 1 - i] = t;
    }
    return r;
}

/* ---------------- values ---------------- */
hval hp_null = { HV_NULL, { 0 } };


hstr *hp_null_str(void) {
    return (hstr *)&hp_empty_str_obj;
}

harr *hp_null_arr(void) {
    static harr *na = NULL;
    if (!na) na = hp_arr_new();
    return na;
}

HKind hp_tag(hval v) { return v.tag; }

const char *hp_kind_name(HKind k) {
    switch (k) {
    case HV_NULL: return "null";
    case HV_INT: return "integer";
    case HV_FLOAT: return "double";
    case HV_BOOL: return "boolean";
    case HV_STR: return "string";
    case HV_ARR: return "array";
    case HV_OBJ: return "object";
    case HV_CLO: return "closure";
    default: return "unknown";
    }
}

hstr *hp_val_to_str(hval v) {
    if (__builtin_expect(v.tag == HV_STR, 1))
        return v.u.s ? v.u.s : hp_null_str();
    switch (v.tag) {
    case HV_NULL: return hp_null_str();
    case HV_INT: return hp_str_from_int(v.u.i);
    case HV_FLOAT: return hp_str_from_double(v.u.f);
    case HV_BOOL: return hp_str_from_bool(v.u.b);
    case HV_ARR: return hp_str_lit("Array");
    case HV_OBJ: return hp_str_lit("Object");
    case HV_CLO: return hp_str_lit("Closure");
    default: return hp_null_str();
    }
}

int64_t hp_val_to_int_slow(hval v) {
    switch (v.tag) {
    case HV_FLOAT: return (int64_t)v.u.f;
    case HV_STR: return hp_str_to_int(v.u.s);
    case HV_INT: return v.u.i;
    case HV_BOOL: return v.u.b ? 1 : 0;
    case HV_NULL: return 0;
    default: return 1;
    }
}

double hp_val_to_float(hval v) {
    if (__builtin_expect(v.tag == HV_STR, 1)) return hp_str_to_double_inline(v.u.s);
    switch (v.tag) {
    case HV_FLOAT: return v.u.f;
    case HV_INT: return (double)v.u.i;
    case HV_BOOL: return v.u.b ? 1.0 : 0.0;
    case HV_NULL: return 0.0;
    default: return 0.0;
    }
}

bool hp_val_to_bool(hval v) {
    switch (v.tag) {
    case HV_NULL: return false;
    case HV_INT: return v.u.i != 0;
    case HV_FLOAT: return v.u.f != 0.0;
    case HV_BOOL: return v.u.b;
    /* PHP's "falsy strings" are "" and the single character "0" - and only
     * those. A non-empty "0"-led string like "00" or "0.0" is truthy. */
    case HV_STR:
        return v.u.s && !(v.u.s->len == 0 ||
                          (v.u.s->len == 1 && v.u.s->data[0] == '0'));
    case HV_ARR: return v.u.a && v.u.a->len > 0;
    /* A property declared with a class type but defaulted to null --
       `public Button $tab = null;` -- is an object slot holding a NULL
       pointer, not a real object. Reading it as unconditionally truthy
       made every `if ($o->f == null)` guard lie, so callers went on to
       dereference the null. An absent object is falsy, as in PHP. */
    case HV_OBJ:
    case HV_CLO: return v.u.p != NULL;
    default: return true;
    }
}

static int64_t hp_key_index(harr *a, hval key);
static bool hp_val_eq_r(hval a, hval b, int depth);

/* PHP ==: arrays are equal when they hold the same key/value pairs, in any
 * order, with loosely equal values. */
static bool hp_arr_loose_eq(harr *x, harr *y, int depth) {
    if (x == y) return true;
    size_t xn = x ? x->len : 0, yn = y ? y->len : 0;
    if (xn != yn) return false;
    if (xn == 0) return true;
    if (depth > 64) return false;            /* cycles: give up conservatively */
    for (size_t i = 0; i < xn; i++) {
        hval key = x->keys ? x->keys[i] : hp_of_int((int64_t)i);
        int64_t j = (!x->keys && !y->keys) ? (int64_t)i : hp_key_index(y, key);
        if (j < 0 || !hp_val_eq_r(x->vals[i], y->vals[j], depth + 1)) return false;
    }
    return true;
}

bool hp_val_eq(hval a, hval b) { return hp_val_eq_r(a, b, 0); }

static bool hp_val_eq_r(hval a, hval b, int depth) {
    if (a.tag == HV_STR && b.tag == HV_STR) return hp_str_eq(a.u.s, b.u.s);
    if (a.tag == HV_ARR && b.tag == HV_ARR) return hp_arr_loose_eq(a.u.a, b.u.a, depth);
    if (a.tag == HV_ARR || b.tag == HV_ARR) {
        /* an array equals only another array, or null/false when empty */
        hval other = a.tag == HV_ARR ? b : a;
        harr *arr = a.tag == HV_ARR ? a.u.a : b.u.a;
        if (other.tag == HV_NULL || other.tag == HV_BOOL)
            return hp_val_to_bool(other) == (arr && arr->len > 0);
        return false;
    }
    if (a.tag == HV_NULL && b.tag == HV_NULL) return true;
    if (a.tag == HV_NULL || b.tag == HV_NULL)
        return hp_val_to_bool(a) == false && hp_val_to_bool(b) == false;
    if (a.tag == HV_BOOL || b.tag == HV_BOOL) return hp_val_to_bool(a) == hp_val_to_bool(b);
    if (a.tag == HV_FLOAT || b.tag == HV_FLOAT || a.tag == HV_INT || b.tag == HV_INT)
        return hp_val_to_float(a) == hp_val_to_float(b);
    return false;
}

int64_t hp_val_cmp(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1))
        return a.u.i < b.u.i ? -1 : (a.u.i > b.u.i ? 1 : 0);
    if (a.tag == HV_STR && b.tag == HV_STR) {
        int r = hp_str_cmp(a.u.s, b.u.s);
        return r < 0 ? -1 : (r > 0 ? 1 : 0);
    }
    double x = hp_val_to_float(a), y = hp_val_to_float(b);
    return x < y ? -1 : (x > y ? 1 : 0);
}

/* ---------------- arrays: COW + freelists + SSE2 SwissTable ---------------- */
static inline void hp_arr_ensure_gc(harr *a) {
    if (__builtin_expect(!a->gc, 0)) {
        hp_gc_register(a, &a->rc, &a->gc, hp_gc_trace_array,
                       hp_gc_clear_array, hp_gc_destroy_array);
    }
}

static inline hval *hp_hval_buf_alloc(size_t cap) {
    if (cap == 4) return (hval *)hp_fl_pop(&hp_fl.hv4_fl, 4 * sizeof(hval));
    if (cap == 8) return (hval *)hp_fl_pop(&hp_fl.hv8_fl, 8 * sizeof(hval));
    return (hval *)hp_malloc_oom(cap * sizeof(hval));
}

static inline void hp_hval_buf_free(hval *buf, size_t cap) {
    if (!buf) return;
    if (cap == 4) { hp_fl_push(&hp_fl.hv4_fl, buf, HP_FL_CAP_HV4); return; }
    if (cap == 8) { hp_fl_push(&hp_fl.hv8_fl, buf, HP_FL_CAP_HV8); return; }
    free(buf);
}

static inline harr *hp_arr_alloc_raw(void) {
    harr *a = (harr *)hp_fl_pop(&hp_fl.harr_fl, sizeof(harr));
    a->len = 0;
    a->cap = 0;
    a->rc = 1;
    a->is_map = false;
    a->next_index = 0;
    a->vals = NULL;
    a->keys = NULL;
    a->index = NULL;
    a->icap = 0;
    a->ibudget = 0;
    a->gc = NULL;
    return a;
}

harr *hp_arr_new(void) {
    return hp_arr_alloc_raw();
}

harr *hp_region_arr_scalars(hp_region *region, size_t len, const hval *values) {
    /* Single bump allocation for both header and payload (16B aligned). */
    size_t hdr_sz = (sizeof(harr) + 15u) & ~(size_t)15u;
    char *mem = (char *)hp_region_alloc(region, hdr_sz + len * sizeof(hval));
    if (__builtin_expect(!mem, 0)) return NULL;
    harr *a = (harr *)mem;
    a->len = len;
    a->cap = len;
    a->rc = 1;
    a->is_map = false;
    a->next_index = (int64_t)len;
    a->keys = NULL;
    a->index = NULL;
    a->icap = 0;
    a->ibudget = 0;
    a->gc = NULL;
    if (len) {
        a->vals = (hval *)(mem + hdr_sz);
        memcpy(a->vals, values, len * sizeof(hval));
    } else {
        a->vals = NULL;
    }
    return a;
}

static void hp_arr_grow(harr *a, size_t need) {
    if (__builtin_expect(need <= a->cap, 1)) return;
    size_t old_cap = a->cap;
    size_t cap;
    if (old_cap == 0) {
        cap = need <= 4 ? 4 : 8;
        while (cap < need) cap *= 2;
        a->vals = hp_hval_buf_alloc(cap);
        if (a->is_map) {
            a->keys = hp_hval_buf_alloc(cap);
            for (size_t i = 0; i < cap; i++) a->keys[i] = hp_null;
        }
    } else {
        cap = old_cap;
        while (cap < need) cap *= 2;
        if (old_cap == 4 && cap == 8) {
            hval *nv = hp_hval_buf_alloc(8);
            memcpy(nv, a->vals, 4 * sizeof(hval));
            hp_hval_buf_free(a->vals, 4);
            a->vals = nv;
            if (a->is_map) {
                hval *nk = hp_hval_buf_alloc(8);
                memcpy(nk, a->keys, 4 * sizeof(hval));
                hp_hval_buf_free(a->keys, 4);
                a->keys = nk;
                for (size_t i = 4; i < 8; i++) a->keys[i] = hp_null;
            }
        } else {
            a->vals = (hval *)realloc(a->vals, cap * sizeof(hval));
            if (__builtin_expect(!a->vals, 0)) {
                fprintf(stderr, "Fatal error: Allowed memory size exhausted\n");
                exit(255);
            }
            if (a->is_map) {
                a->keys = (hval *)realloc(a->keys, cap * sizeof(hval));
                if (__builtin_expect(!a->keys, 0)) {
                    fprintf(stderr, "Fatal error: Allowed memory size exhausted\n");
                    exit(255);
                }
                for (size_t i = old_cap; i < cap; i++) a->keys[i] = hp_null;
            }
        }
    }
    a->cap = cap;
}

static void hp_arr_index_rebuild(harr *a, uint32_t icap);
static void hp_arr_index_del(harr *a, size_t valslot);
static void hp_arr_index_update_slot(harr *a, size_t old_slot, size_t new_slot);
static uint32_t hp_arr_index_cap_for(size_t len);
static void hp_arr_set_impl(harr *a, hval idx, hval v, bool take_v);

harr *hp_arr_clone(harr *a) {
    harr *r = hp_arr_alloc_raw();
    r->is_map = a->is_map;
    r->next_index = a->next_index;
    if (a->len) hp_arr_grow(r, a->len);
    bool has_gc = false;
    for (size_t i = 0; i < a->len; i++) {
        /* deep clone: nested arrays get value semantics too */
        if (a->vals[i].tag == HV_ARR && a->vals[i].u.a) {
            r->vals[i] = hp_of_arr(hp_arr_clone(a->vals[i].u.a));
            has_gc = true;
        } else {
            r->vals[i] = a->vals[i];
            if (r->vals[i].tag >= HV_STR) hp_val_rc_inc_inline(r->vals[i]);
            if (hp_is_gc_tag(r->vals[i].tag)) has_gc = true;
        }
        if (r->is_map) {
            r->keys[i] = a->keys[i];
            if (r->keys[i].tag >= HV_STR) hp_val_rc_inc_inline(r->keys[i]);
            if (hp_is_gc_tag(r->keys[i].tag)) has_gc = true;
        }
    }
    r->len = a->len;
    if (has_gc) hp_arr_ensure_gc(r);
    if (r->is_map && r->len >= 4) hp_arr_index_rebuild(r, hp_arr_index_cap_for(r->len));
    return r;
}

/* value-assignment helper: clone arrays, pass everything else through.
 * Strings are immutable so sharing them is safe. */
hval hp_val_clone_v(hval v) {
    if (v.tag == HV_ARR && v.u.a) return hp_of_arr(hp_arr_clone(v.u.a));
    return v;
}

harr *hp_arr_of(int n, const hval *vals) {
    harr *a = hp_arr_alloc_raw();
    if (n <= 0) return a;
    size_t un = (size_t)n;
    size_t cap = un <= 4 ? 4 : (un <= 8 ? 8 : un);
    a->vals = hp_hval_buf_alloc(cap);
    a->cap = cap;
    a->len = un;
    a->next_index = (int64_t)un;
    bool has_gc = false;
    for (size_t i = 0; i < un; i++) {
        hval v = vals[i];
        if (v.tag >= HV_STR) {
            hp_val_rc_inc_inline(v);
            if (hp_is_gc_tag(v.tag)) has_gc = true;
        }
        a->vals[i] = v;
    }
    if (__builtin_expect(has_gc, 0)) hp_arr_ensure_gc(a);
    return a;
}

harr *hp_arr_of_take(int n, const hval *vals) {
    if (__builtin_expect(n <= 0, 0)) return hp_arr_alloc_raw();
    harr *a = (harr *)hp_fl_pop(&hp_fl.harr_fl, sizeof(harr));
    size_t un = (size_t)n;
    size_t cap = un <= 4 ? 4 : (un <= 8 ? 8 : un);
    hval *dst = hp_hval_buf_alloc(cap);
    a->len = un;
    a->cap = cap;
    a->rc = 1;
    a->is_map = false;
    a->next_index = (int64_t)un;
    a->vals = dst;
    a->keys = NULL;
    a->index = NULL;
    a->icap = 0;
    a->ibudget = 0;
    a->gc = NULL;
    bool has_gc = false;
    for (size_t i = 0; i < un; i++) {
        hval v = vals[i];
        dst[i] = v;
        if (__builtin_expect(hp_is_gc_tag(v.tag), 0)) has_gc = true;
    }
    if (__builtin_expect(has_gc, 0)) hp_arr_ensure_gc(a);
    return a;
}

harr *hp_map_of(int n, const hval *kvs) {
    harr *a = hp_arr_alloc_raw();
    a->is_map = true;
    int pairs = n / 2;
    if (pairs > 0) hp_arr_grow(a, (size_t)pairs);
    for (int i = 0; i < pairs; i++)
        hp_arr_set_impl(a, kvs[2 * i], kvs[2 * i + 1], false);
    return a;
}

harr *hp_map_of_take(int n, const hval *kvs) {
    harr *a = hp_arr_alloc_raw();
    a->is_map = true;
    int pairs = n / 2;
    if (pairs > 0) hp_arr_grow(a, (size_t)pairs);
    for (int i = 0; i < pairs; i++) {
        hp_arr_set_impl(a, kvs[2 * i], kvs[2 * i + 1], true);
        hp_val_rc_dec_inline(kvs[2 * i]);
    }
    return a;
}

static void hp_arr_index_add(harr *a, size_t valslot);

/* A list that became a map (a string or out-of-order key was set, or a
 * builtin flagged it) needs a key per existing element: its position.
 * Without this the old elements' keys were uninitialised memory, so
 * `$a = [1]; $a["k"] = 2; $a[0]` found nothing. */
static void hp_arr_ensure_keys(harr *a) {
    if (!a->is_map || a->keys) return;
    if (a->cap == 0) {
        hp_arr_grow(a, 4);
        return;
    }
    a->keys = hp_hval_buf_alloc(a->cap);
    for (size_t i = 0; i < a->cap; i++)
        a->keys[i] = i < a->len ? hp_of_int((int64_t)i) : hp_null;
}

void hp_arr_push(harr *a, hval v) {
    /* Low-level mutation: callers without an owner slot must pass writable
     * storage. COW belongs in hp_arr_push_v/owner helpers, which can return
     * or install the detached pointer. */
    if (__builtin_expect(!a, 0)) return;
    if (__builtin_expect(a->is_map, 0)) hp_arr_ensure_keys(a);
    if (__builtin_expect(a->len >= a->cap, 0)) hp_arr_grow(a, a->len + 1);
    if (v.tag >= HV_STR) {
        hp_val_rc_inc_inline(v);
        if (__builtin_expect(hp_is_gc_tag(v.tag), 0)) hp_arr_ensure_gc(a);
    }
    a->vals[a->len] = v;
    if (__builtin_expect(a->is_map, 0)) a->keys[a->len] = hp_of_int(a->next_index);
    a->len++;
    a->next_index++;
    if (__builtin_expect(a->is_map && a->index, 0)) hp_arr_index_add(a, a->len - 1);
}

void hp_arr_push_take(harr *a, hval v) {
    if (__builtin_expect(!a, 0)) { hp_val_rc_dec_inline(v); return; }
    if (__builtin_expect(a->is_map, 0)) hp_arr_ensure_keys(a);
    if (__builtin_expect(a->len >= a->cap, 0)) hp_arr_grow(a, a->len + 1);
    if (__builtin_expect(hp_is_gc_tag(v.tag), 0)) hp_arr_ensure_gc(a);
    a->vals[a->len] = v;
    if (__builtin_expect(a->is_map, 0)) a->keys[a->len] = hp_of_int(a->next_index);
    a->len++;
    a->next_index++;
    if (__builtin_expect(a->is_map && a->index, 0)) hp_arr_index_add(a, a->len - 1);
}

/* PHP `$a[] = v`: push and return the array (hval wrapper) so the
 * expression also works as a value. */
hval hp_arr_push_v(harr *a, hval v) {
    if (!a) a = hp_arr_new();
    a = hp_arr_cow(a);      /* COW: mutate the writable copy, not a shared one */
    hp_arr_push(a, v);
    return hp_of_arr(a);
}

hval hp_arr_push_v_take(harr *a, hval v) {
    if (!a) a = hp_arr_new();
    a = hp_arr_cow(a);
    hp_arr_push_take(a, v);
    return hp_of_arr(a);
}

/* PHP `$a[] = v` where the container is a runtime hval (boxed by-ref
 * capture / untyped slot): push and return the container so the caller
 * can store it back (the push may have cloned the array under COW). */
harr *hp_val_to_arr(hval v) {
    if (v.tag == HV_ARR && v.u.a) return v.u.a;
    return hp_arr_new();   /* PHP cast semantics: null/scalar -> [] */
}

hval hp_arr_push_vv(hval container, hval v) {
    if (container.tag != HV_ARR || !container.u.a) {
        /* PHP auto-vivification: pushing into null creates the array */
        if (container.tag == HV_NULL) {
            harr *na = hp_arr_new();
            hp_arr_push(na, v);
            return hp_of_arr(na);
        }
        return container;
    }
    harr *a = hp_arr_cow(container.u.a);
    hp_arr_push(a, v);
    return hp_of_arr(a);
}

hval hp_arr_push_vv_take(hval container, hval v) {
    if (container.tag != HV_ARR || !container.u.a) {
        if (container.tag == HV_NULL) {
            harr *na = hp_arr_new();
            hp_arr_push_take(na, v);
            return hp_of_arr(na);
        }
        hp_val_rc_dec_inline(v);
        return container;
    }
    harr *a = hp_arr_cow(container.u.a);
    hp_arr_push_take(a, v);
    return hp_of_arr(a);
}

hval hp_arr_pop(harr *a) {
    if (!a || a->len == 0) return hp_null;
    a = hp_arr_cow(a);
    hp_mru_invalidate_arr(a);
    if (a->is_map && a->index) hp_arr_index_del(a, a->len - 1);
    hval v = a->vals[--a->len];
    a->vals[a->len] = hp_null; /* transfer the entry owner to the result */
    if (a->is_map) { hp_val_rc_dec_inline(a->keys[a->len]); a->keys[a->len] = hp_null; }
    return v;
}

hval hp_arr_shift(harr *a) {
    if (!a || a->len == 0) return hp_null;
    a = hp_arr_cow(a);
    hp_mru_invalidate_arr(a);
    hval v = a->vals[0];
    a->vals[0] = hp_null; /* transfer; shifted owners are not duplicated */
    if (a->is_map) hp_val_rc_dec_inline(a->keys[0]);
    memmove(a->vals, a->vals + 1, (a->len - 1) * sizeof(hval));
    if (a->is_map) memmove(a->keys, a->keys + 1, (a->len - 1) * sizeof(hval));
    a->len--;
    if (a->is_map) a->keys[a->len] = hp_null;
    /* every slot moved: re-index (the old index pointed one slot off) */
    if (a->is_map && a->index) hp_arr_index_rebuild(a, hp_arr_index_cap_for(a->len));
    return v;
}

void hp_arr_unshift(harr *a, hval v) {
    a = hp_arr_cow(a);
    hp_mru_invalidate_arr(a);
    hp_arr_grow(a, a->len + 1);
    memmove(a->vals + 1, a->vals, a->len * sizeof(hval));
    if (a->is_map) memmove(a->keys + 1, a->keys, a->len * sizeof(hval));
    if (v.tag >= HV_STR) {
        hp_val_rc_inc_inline(v);
        if (hp_is_gc_tag(v.tag)) hp_arr_ensure_gc(a);
    }
    a->vals[0] = v;
    if (a->is_map) a->keys[0] = hp_of_int(a->next_index++);
    a->len++;
    if (a->is_map && a->index) hp_arr_index_rebuild(a, hp_arr_index_cap_for(a->len));
}

/* strict array-key comparison (PHP array keys): only int==int and
 * str==str match. The loose hp_val_eq would accept 0 == "a" because the
 * numeric conversion of "a" is 0 — that corrupted mixed-key maps. */
static inline bool hp_key_eq(hval a, hval b) {
    if (a.tag == HV_INT && b.tag == HV_INT) return a.u.i == b.u.i;
    if (a.tag == HV_STR && b.tag == HV_STR) return hp_str_eq_inline(a.u.s, b.u.s);
    return false;
}

/* ---- 16-way SSE2 SwissTable map index ----
 * Single calloc block pointed to by a->index (preserving struct harr ABI):
 *   bytes [0 .. icap + 16)         : uint8_t ctrl[icap + 16] (last 16 mirror [0..15])
 *   bytes [icap + 16 .. 5*icap+16) : uint32_t slots[icap] (0-based dense index)
 * Control byte encoding (bit 7 = 1 iff FULL):
 *   HP_SWISS_EMPTY   = 0x00u (matches calloc & hpbi_arr_clear memset(0, icap*4))
 *   HP_SWISS_DELETED = 0x01u
 *   HP_SWISS_FULL    = 0x80u | (h >> 25)
 */
#define HP_SWISS_EMPTY   0x00u
#define HP_SWISS_DELETED 0x01u

HP_ALWAYS_INLINE uint64_t hp_wy_mum(uint64_t a, uint64_t b) {
    hp_u128 r = (hp_u128)a * (hp_u128)b;
    return (uint64_t)r ^ (uint64_t)(r >> 64);
}

HP_ALWAYS_INLINE uint64_t hp_swiss_hash_int64(int64_t k) {
    return hp_wy_mum((uint64_t)k ^ 0xA0761D6478BD642FULL, 0xE7037ED1A0B428DBULL);
}

/* Word-at-a-time 64-bit WyHash for internal SwissTable map probing.
 * Pure read-only (never mutates .rodata hstr->hash; hp_str_hash keeps
 * exact FNV-1a-32 unchanged for ABI/rodata compatibility).
 * For strings <= 16B this takes ~6 cycles vs ~40+ cycles for byte FNV-1a. */
HP_ALWAYS_INLINE uint64_t hp_swiss_hash_str64(const hstr *s) {
    const char *p = s->data;
    size_t n = s->len;
    uint64_t a = 0, b = 0;
    if (__builtin_expect(n <= 16, 1)) {
        if (n >= 8) {
            memcpy(&a, p, 8);
            memcpy(&b, p + n - 8, 8);
        } else if (n >= 4) {
            uint32_t x, y;
            memcpy(&x, p, 4);
            memcpy(&y, p + n - 4, 4);
            a = x;
            b = y;
        } else if (n > 0) {
            a = ((uint64_t)(unsigned char)p[0] << 16) |
                ((uint64_t)(unsigned char)p[n >> 1] << 8) |
                (uint64_t)(unsigned char)p[n - 1];
        }
        return hp_wy_mum(a ^ 0xA0761D6478BD642FULL, b ^ (n ^ 0xE7037ED1A0B428DBULL));
    }
    uint64_t seed = 0xA0761D6478BD642FULL ^ n;
    size_t rem = n;
    while (rem > 16) {
        memcpy(&a, p, 8);
        memcpy(&b, p + 8, 8);
        seed = hp_wy_mum(a ^ seed, b ^ 0xE7037ED1A0B428DBULL);
        p += 16;
        rem -= 16;
    }
    memcpy(&a, p + rem - 16, 8);
    memcpy(&b, p + rem - 8, 8);
    return hp_wy_mum(a ^ seed, b ^ 0x8EBC6AF09C88C6E3ULL);
}

static inline uint8_t hp_swiss_h2(uint64_t h) {
    return (uint8_t)(0x80u | (uint32_t)(h >> 57));
}

static inline uint8_t *hp_swiss_ctrl(const harr *a) {
    return (uint8_t *)a->index;
}

static inline uint32_t *hp_swiss_slots(const harr *a) {
    return (uint32_t *)((uint8_t *)a->index + (size_t)a->icap + 16u);
}

static inline void hp_swiss_set_ctrl(uint8_t *ctrl, uint32_t mask, uint32_t pos, uint8_t val) {
    ctrl[pos] = val;
    ctrl[((pos - 16u) & mask) + 16u] = val;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int64_t hp_swiss_find_int(const harr *a, int64_t key) {
    uint32_t mask = a->icap - 1u;
    uint64_t h = hp_swiss_hash_int64(key);
    uint8_t tag = hp_swiss_h2(h);
    const uint8_t *ctrl = hp_swiss_ctrl(a);
    const uint32_t *slots = hp_swiss_slots(a);
    const hval *keys = a->keys;
    uint32_t pos = (uint32_t)h & mask;
    uint32_t stride = 0;
#ifdef HP_HAVE_SSE2
    __m128i needle = _mm_set1_epi8((char)tag);
    __m128i zero = _mm_setzero_si128();
    for (;;) {
        __m128i g = _mm_loadu_si128((const __m128i *)(ctrl + pos));
        uint32_t match = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(g, needle));
        while (match) {
            uint32_t bit = (uint32_t)__builtin_ctz(match);
            match &= match - 1u;
            uint32_t entry = slots[(pos + bit) & mask];
            hval k = keys[entry];
            if (__builtin_expect(k.tag == HV_INT && k.u.i == key, 1))
                return (int64_t)entry;
        }
        if (__builtin_expect(_mm_movemask_epi8(_mm_cmpeq_epi8(g, zero)) != 0, 1))
            return -1;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#else
    for (;;) {
        bool saw_empty = false;
        for (uint32_t bit = 0; bit < 16u; bit++) {
            uint8_t c = ctrl[pos + bit];
            if (c == tag) {
                uint32_t entry = slots[(pos + bit) & mask];
                hval k = keys[entry];
                if (k.tag == HV_INT && k.u.i == key) return (int64_t)entry;
            } else if (c == HP_SWISS_EMPTY) {
                saw_empty = true;
            }
        }
        if (saw_empty) return -1;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#endif
}

HP_ALWAYS_INLINE bool hp_str_short_bytes_eq(const char *a, const char *b, size_t n) {
    if (n >= 8) {
        uint64_t a0, b0, a1, b1;
        memcpy(&a0, a, 8); memcpy(&b0, b, 8);
        memcpy(&a1, a + n - 8, 8); memcpy(&b1, b + n - 8, 8);
        return ((a0 ^ b0) | (a1 ^ b1)) == 0;
    }
    if (n >= 4) {
        uint32_t a0, b0, a1, b1;
        memcpy(&a0, a, 4); memcpy(&b0, b, 4);
        memcpy(&a1, a + n - 4, 4); memcpy(&b1, b + n - 4, 4);
        return ((a0 ^ b0) | (a1 ^ b1)) == 0;
    }
    if (n == 0) return true;
    if (a[0] != b[0]) return false;
    if (n == 1) return true;
    if (a[n - 1] != b[n - 1]) return false;
    return n == 2 || a[1] == b[1];
}

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
static int64_t hp_swiss_find_str_long(harr *a, hstr *key) {
    uint32_t mask = a->icap - 1u;
    uint64_t h = hp_swiss_hash_str64(key);
    uint8_t tag = hp_swiss_h2(h);
    const uint8_t *ctrl = hp_swiss_ctrl(a);
    const uint32_t *slots = hp_swiss_slots(a);
    const hval *keys = a->keys;
    size_t klen = key->len;
    const char *kdata = key->data;
    uint32_t pos = (uint32_t)h & mask;
    uint32_t stride = 0;
#ifdef HP_HAVE_SSE2
    __m128i needle = _mm_set1_epi8((char)tag);
    __m128i zero = _mm_setzero_si128();
    for (;;) {
        __m128i g = _mm_loadu_si128((const __m128i *)(ctrl + pos));
        uint32_t match = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(g, needle));
        while (match) {
            uint32_t bit = (uint32_t)__builtin_ctz(match);
            match &= match - 1u;
            uint32_t entry = slots[(pos + bit) & mask];
            hval k = keys[entry];
            if (k.tag == HV_STR && k.u.s) {
                hstr *ks = k.u.s;
                if (ks == key || (ks->len == klen && hp_str_bytes_eq(ks->data, kdata, klen))) {
#ifdef HP_RUNTIME_NO_THREADS
                    hp_mru.arr = a; hp_mru.key = key; hp_mru.stored = ks; hp_mru.slot = entry;
#else
                    if (!hp_threads_started) {
                        hp_mru.arr = a; hp_mru.key = key; hp_mru.stored = ks; hp_mru.slot = entry;
                    }
#endif
                    return (int64_t)entry;
                }
            }
        }
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(g, zero)) != 0) return -1;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#else
    for (;;) {
        bool saw_empty = false;
        for (uint32_t bit = 0; bit < 16u; bit++) {
            uint8_t c = ctrl[pos + bit];
            if (c == tag) {
                uint32_t entry = slots[(pos + bit) & mask];
                hval k = keys[entry];
                if (k.tag == HV_STR && k.u.s &&
                    (k.u.s == key || (k.u.s->len == klen && hp_str_bytes_eq(k.u.s->data, kdata, klen))))
                    return (int64_t)entry;
            } else if (c == HP_SWISS_EMPTY) saw_empty = true;
        }
        if (saw_empty) return -1;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#endif
}

/* Leaf (call-free) SSE2 SwissTable string lookup for keys <= 16 bytes. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int64_t hp_swiss_find_str(harr *a, hstr *key) {
    size_t klen = key->len;
    if (__builtin_expect(klen > 16u, 0)) return hp_swiss_find_str_long(a, key);
    const char *kdata = key->data;
    uint64_t wa = 0, wb = 0;
    if (klen >= 8) {
        memcpy(&wa, kdata, 8);
        memcpy(&wb, kdata + klen - 8, 8);
    } else if (klen >= 4) {
        uint32_t x, y;
        memcpy(&x, kdata, 4);
        memcpy(&y, kdata + klen - 4, 4);
        wa = x;
        wb = y;
    } else if (klen > 0) {
        wa = ((uint64_t)(unsigned char)kdata[0] << 16) |
             ((uint64_t)(unsigned char)kdata[klen >> 1] << 8) |
             (uint64_t)(unsigned char)kdata[klen - 1];
    }
    uint64_t h = hp_wy_mum(wa ^ 0xA0761D6478BD642FULL, wb ^ (klen ^ 0xE7037ED1A0B428DBULL));
    uint32_t mask = a->icap - 1u;
    uint8_t tag = hp_swiss_h2(h);
    const uint8_t *ctrl = hp_swiss_ctrl(a);
    const uint32_t *slots = hp_swiss_slots(a);
    const hval *keys = a->keys;
    uint32_t pos = (uint32_t)h & mask;
    uint32_t stride = 0;
#ifdef HP_HAVE_SSE2
    __m128i needle = _mm_set1_epi8((char)tag);
    __m128i zero = _mm_setzero_si128();
    for (;;) {
        __m128i g = _mm_loadu_si128((const __m128i *)(ctrl + pos));
        uint32_t match = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(g, needle));
        while (match) {
            uint32_t bit = (uint32_t)__builtin_ctz(match);
            match &= match - 1u;
            uint32_t entry = slots[(pos + bit) & mask];
            hval k = keys[entry];
            if (__builtin_expect(k.tag == HV_STR && k.u.s != NULL, 1)) {
                hstr *ks = k.u.s;
                if (ks == key || (ks->len == klen && hp_str_short_bytes_eq(ks->data, kdata, klen))) {
#ifdef HP_RUNTIME_NO_THREADS
                    hp_mru.arr = a;
                    hp_mru.key = key;
                    hp_mru.stored = ks;
                    hp_mru.slot = entry;
#else
                    if (__builtin_expect(!hp_threads_started, 1)) {
                        hp_mru.arr = a;
                        hp_mru.key = key;
                        hp_mru.stored = ks;
                        hp_mru.slot = entry;
                    }
#endif
                    return (int64_t)entry;
                }
            }
        }
        if (__builtin_expect(_mm_movemask_epi8(_mm_cmpeq_epi8(g, zero)) != 0, 1))
            return -1;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#else
    for (;;) {
        bool saw_empty = false;
        for (uint32_t bit = 0; bit < 16u; bit++) {
            uint8_t c = ctrl[pos + bit];
            if (c == tag) {
                uint32_t entry = slots[(pos + bit) & mask];
                hval k = keys[entry];
                if (k.tag == HV_STR && k.u.s &&
                    (k.u.s == key || (k.u.s->len == klen && hp_str_short_bytes_eq(k.u.s->data, kdata, klen))))
                    return (int64_t)entry;
            } else if (c == HP_SWISS_EMPTY) {
                saw_empty = true;
            }
        }
        if (saw_empty) return -1;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#endif
}

static inline void hp_swiss_insert_raw(uint8_t *ctrl, uint32_t *slots, uint32_t mask,
                                       uint64_t h, uint32_t valslot, uint32_t *ibudget) {
    uint8_t tag = hp_swiss_h2(h);
    uint32_t pos = (uint32_t)h & mask;
    uint32_t stride = 0;
#ifdef HP_HAVE_SSE2
    for (;;) {
        __m128i g = _mm_loadu_si128((const __m128i *)(ctrl + pos));
        uint32_t avail = (~(uint32_t)_mm_movemask_epi8(g)) & 0xFFFFu;
        if (__builtin_expect(avail != 0, 1)) {
            uint32_t idx = (pos + (uint32_t)__builtin_ctz(avail)) & mask;
            if (ibudget && ctrl[idx] == HP_SWISS_EMPTY && *ibudget) (*ibudget)--;
            hp_swiss_set_ctrl(ctrl, mask, idx, tag);
            slots[idx] = valslot;
            return;
        }
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#else
    for (;;) {
        for (uint32_t bit = 0; bit < 16u; bit++) {
            uint32_t idx = (pos + bit) & mask;
            if (!(ctrl[idx] & 0x80u)) {
                if (ibudget && ctrl[idx] == HP_SWISS_EMPTY && *ibudget) (*ibudget)--;
                hp_swiss_set_ctrl(ctrl, mask, idx, tag);
                slots[idx] = valslot;
                return;
            }
        }
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#endif
}

static int64_t hp_key_index_slow(harr *a, hval key) {
    if (a->is_map) {
        if (__builtin_expect(a->index != NULL, 1)) {
            if (key.tag == HV_STR && key.u.s) return hp_swiss_find_str(a, key.u.s);
            if (key.tag == HV_INT) return hp_swiss_find_int(a, key.u.i);
        }
        for (size_t i = 0; i < a->len; i++)
            if (hp_key_eq(a->keys[i], key)) return (int64_t)i;
        return -1;
    }
    if (key.tag == HV_STR) return -1; /* string index on list */
    int64_t i = hp_val_to_int(key);
    if (i < 0 || (size_t)i >= a->len) return -1;
    return i;
}

HP_ALWAYS_INLINE int64_t hp_key_index_inline(harr *a, hval key) {
    if (__builtin_expect(a->is_map && key.tag == HV_STR && key.u.s != NULL, 1)) {
#ifdef HP_RUNTIME_NO_THREADS
        if (__builtin_expect(a == hp_mru.arr && key.u.s == hp_mru.key &&
                             hp_mru.slot < a->len &&
                             a->keys[hp_mru.slot].tag == HV_STR &&
                             a->keys[hp_mru.slot].u.s == hp_mru.stored, 1))
            return (int64_t)hp_mru.slot;
#else
        if (__builtin_expect(!hp_threads_started &&
                             a == hp_mru.arr && key.u.s == hp_mru.key &&
                             hp_mru.slot < a->len &&
                             a->keys[hp_mru.slot].tag == HV_STR &&
                             a->keys[hp_mru.slot].u.s == hp_mru.stored, 1))
            return (int64_t)hp_mru.slot;
#endif
        if (__builtin_expect(a->index != NULL, 1))
            return hp_swiss_find_str(a, key.u.s);
    }
    return hp_key_index_slow(a, key);
}

static int64_t hp_key_index(harr *a, hval key) {
    return hp_key_index_inline(a, key);
}

/* Index capacity for `len` live entries: power of two >= 16 with load <= 7/8. */
static uint32_t hp_arr_index_cap_for(size_t len) {
    uint32_t cap = 16u;
    size_t min_cap = len + (len >> 2) + 2u;
    while ((size_t)cap < min_cap) cap *= 2u;
    return cap;
}

static void hp_arr_index_rebuild(harr *a, uint32_t icap) {
    if (icap < 16u) icap = 16u;
    while (a->len >= (size_t)((icap * 7u) >> 3)) icap *= 2u;
    free(a->index);
    size_t bytes = (size_t)icap + 16u + (size_t)icap * sizeof(uint32_t);
    a->index = (uint32_t *)calloc(1, bytes);
    if (__builtin_expect(!a->index, 0)) {
        fprintf(stderr, "Fatal error: Allowed memory size exhausted\n");
        exit(255);
    }
    a->icap = icap;
    uint32_t max_load = (icap * 7u) >> 3;
    a->ibudget = max_load - (uint32_t)a->len;
    uint8_t *ctrl = hp_swiss_ctrl(a);
    uint32_t *slots = hp_swiss_slots(a);
    uint32_t mask = icap - 1u;
    for (size_t i = 0; i < a->len; i++) {
        hval k = a->keys[i];
        uint64_t h;
        if (k.tag == HV_INT) h = hp_swiss_hash_int64(k.u.i);
        else if (k.tag == HV_STR && k.u.s) h = hp_swiss_hash_str64(k.u.s);
        else continue;
        hp_swiss_insert_raw(ctrl, slots, mask, h, (uint32_t)i, NULL);
    }
}

static void hp_arr_index_add(harr *a, size_t valslot) {
    hval k = a->keys[valslot];
    if (k.tag != HV_INT && !(k.tag == HV_STR && k.u.s)) return;
    if (!a->index) {
        if (a->len < 4) return;
        hp_arr_index_rebuild(a, hp_arr_index_cap_for(a->len));
        return;
    }
    if (__builtin_expect(a->ibudget == 0, 0)) {
        hp_arr_index_rebuild(a, hp_arr_index_cap_for(a->len));
        return;
    }
    uint64_t h = (k.tag == HV_INT) ? hp_swiss_hash_int64(k.u.i) : hp_swiss_hash_str64(k.u.s);
    hp_swiss_insert_raw(hp_swiss_ctrl(a), hp_swiss_slots(a), a->icap - 1u,
                        h, (uint32_t)valslot, &a->ibudget);
}

static void hp_arr_index_del(harr *a, size_t valslot) {
    if (!a->index) return;
    hval k = a->keys[valslot];
    uint64_t h;
    if (k.tag == HV_INT) h = hp_swiss_hash_int64(k.u.i);
    else if (k.tag == HV_STR && k.u.s) h = hp_swiss_hash_str64(k.u.s);
    else return;
    uint32_t mask = a->icap - 1u;
    uint8_t tag = hp_swiss_h2(h);
    uint8_t *ctrl = hp_swiss_ctrl(a);
    uint32_t *slots = hp_swiss_slots(a);
    uint32_t pos = (uint32_t)h & mask;
    uint32_t stride = 0;
#ifdef HP_HAVE_SSE2
    __m128i needle = _mm_set1_epi8((char)tag);
    __m128i zero = _mm_setzero_si128();
    for (;;) {
        __m128i g = _mm_loadu_si128((const __m128i *)(ctrl + pos));
        uint32_t match = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(g, needle));
        while (match) {
            uint32_t bit = (uint32_t)__builtin_ctz(match);
            match &= match - 1u;
            uint32_t idx = (pos + bit) & mask;
            if (slots[idx] == (uint32_t)valslot) {
                hp_swiss_set_ctrl(ctrl, mask, idx, HP_SWISS_DELETED);
                if (a->ibudget) a->ibudget--;
                return;
            }
        }
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(g, zero)) != 0) return;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#else
    for (;;) {
        bool saw_empty = false;
        for (uint32_t bit = 0; bit < 16u; bit++) {
            uint8_t c = ctrl[pos + bit];
            if (c == tag) {
                uint32_t idx = (pos + bit) & mask;
                if (slots[idx] == (uint32_t)valslot) {
                    hp_swiss_set_ctrl(ctrl, mask, idx, HP_SWISS_DELETED);
                    if (a->ibudget) a->ibudget--;
                    return;
                }
            } else if (c == HP_SWISS_EMPTY) {
                saw_empty = true;
            }
        }
        if (saw_empty) return;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#endif
}

static void hp_arr_index_update_slot(harr *a, size_t old_slot, size_t new_slot) {
    if (!a->index) return;
    hval k = a->keys[old_slot];
    uint64_t h;
    if (k.tag == HV_INT) h = hp_swiss_hash_int64(k.u.i);
    else if (k.tag == HV_STR && k.u.s) h = hp_swiss_hash_str64(k.u.s);
    else return;
    uint32_t mask = a->icap - 1u;
    uint8_t tag = hp_swiss_h2(h);
    const uint8_t *ctrl = hp_swiss_ctrl(a);
    uint32_t *slots = hp_swiss_slots(a);
    uint32_t pos = (uint32_t)h & mask;
    uint32_t stride = 0;
#ifdef HP_HAVE_SSE2
    __m128i needle = _mm_set1_epi8((char)tag);
    __m128i zero = _mm_setzero_si128();
    for (;;) {
        __m128i g = _mm_loadu_si128((const __m128i *)(ctrl + pos));
        uint32_t match = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(g, needle));
        while (match) {
            uint32_t bit = (uint32_t)__builtin_ctz(match);
            match &= match - 1u;
            uint32_t idx = (pos + bit) & mask;
            if (slots[idx] == (uint32_t)old_slot) {
                slots[idx] = (uint32_t)new_slot;
                return;
            }
        }
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(g, zero)) != 0) return;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#else
    for (;;) {
        bool saw_empty = false;
        for (uint32_t bit = 0; bit < 16u; bit++) {
            uint8_t c = ctrl[pos + bit];
            if (c == tag) {
                uint32_t idx = (pos + bit) & mask;
                if (slots[idx] == (uint32_t)old_slot) {
                    slots[idx] = (uint32_t)new_slot;
                    return;
                }
            } else if (c == HP_SWISS_EMPTY) {
                saw_empty = true;
            }
        }
        if (saw_empty) return;
        stride += 16u;
        pos = (pos + stride) & mask;
    }
#endif
}

/* shiftless deletion: swap-with-last keeps O(1) unset and preserves the
 * hash index without slot shifting (iteration order for maps is therefore
 * not insertion-ordered after unset — documented tradeoff). */
void hp_arr_unset(harr *a, hval key) {
    /* Raw mutator; callers with a variable slot must use an owner helper. */
    if (!a) return;
    int64_t i = hp_key_index_inline(a, key);
    if (i < 0) return;
    hp_mru_invalidate_arr(a);
    if (!a->is_map) {
        /* PHP: unset($list[2]) leaves keys 0,1,3,4 (and the next push still
         * gets the old next index). The swap below would renumber a list, so
         * give it explicit keys first. */
        a->is_map = true;
        hp_arr_ensure_keys(a);
        if (a->len >= 4) {
            hp_arr_index_rebuild(a, hp_arr_index_cap_for(a->len));
        } else if (a->index) {
            free(a->index);
            a->index = NULL;
            a->icap = 0;
            a->ibudget = 0;
        }
    }
    size_t last = a->len - 1;
    /* Update SwissTable index BEFORE releasing a->keys[i], because releasing
     * the string may recycle its header onto the freelist before hashing! */
    if ((size_t)i != last) {
        if (a->is_map && a->index) {
            hp_arr_index_del(a, (size_t)i);
            hp_arr_index_update_slot(a, last, (size_t)i);
        }
        hval old_val = a->vals[i];
        hval old_key = a->is_map ? a->keys[i] : hp_null;
        if (a->is_map && a->keys) {
            a->keys[i] = a->keys[last];
            a->keys[last] = hp_null;
        }
        a->vals[i] = a->vals[last];
        a->vals[last] = hp_null; /* move the last entry into the removed slot */
        a->len = last;
        hp_val_rc_dec_inline(old_val);
        if (a->is_map) hp_val_rc_dec_inline(old_key);
    } else {
        if (a->is_map && a->index) hp_arr_index_del(a, (size_t)i);
        hval old_val = a->vals[i];
        hval old_key = a->is_map ? a->keys[i] : hp_null;
        a->vals[i] = hp_null;
        if (a->is_map && a->keys) a->keys[i] = hp_null;
        a->len = last;
        hp_val_rc_dec_inline(old_val);
        if (a->is_map) hp_val_rc_dec_inline(old_key);
    }
    if (a->index && a->ibudget == 0)
        hp_arr_index_rebuild(a, hp_arr_index_cap_for(a->len));
}

hval hp_arr_unset_owner(harr **owner, hval key) {
    if (owner && *owner) {
        *owner = hp_arr_cow(*owner);
        hp_arr_unset(*owner, key);
    }
    return hp_null;
}

hval hp_arr_unset_hval_owner(hval *owner, hval key) {
    if (owner && owner->tag == HV_ARR && owner->u.a) {
        owner->u.a = hp_arr_cow(owner->u.a);
        hp_arr_unset(owner->u.a, key);
    }
    return hp_null;
}

hval hp_arr_get(harr *a, hval idx) {
    if (__builtin_expect(!a, 0)) return hp_null;
    if (!a->is_map && idx.tag == HV_INT) {
        if (__builtin_expect((uint64_t)idx.u.i < (uint64_t)a->len, 1))
            return a->vals[idx.u.i];
        return hp_null;
    }
    int64_t i = hp_key_index_inline(a, idx);
    if (i < 0) return hp_null; /* PHP notice + null; we return null */
    return a->vals[i];
}

hval hp_arr_get_unchecked(harr *a, int64_t idx) {
    /* This entry point is only emitted for the compiler's canonical
     * `for ($i = 0; $i < count($a); $i++)` proof with a stable array. */
    /* Maps can have holes or string keys, so retain normal lookup semantics. */
    if (__builtin_expect(a->is_map, 0)) return hp_arr_get(a, hp_of_int(idx));
    return a->vals[idx];
}

void *hp_move_ptr(void *slot) {
    void *value = NULL;
    if (!slot) return NULL;
    memcpy(&value, slot, sizeof(value));
    memset(slot, 0, sizeof(value));
    return value;
}

hval hp_move_hval(hval *slot) {
    if (!slot) return hp_null;
    hval value = *slot;
    *slot = hp_null;
    return value;
}

/* Linear element extraction: the compiler only permits this for collections
 * whose element type is statically linear, so there must be no collection
 * aliases. Refuse a violated invariant rather than silently copying a value. */
hval hp_arr_take(harr *a, hval idx) {
    if (!a) return hp_null;
    if (!a->is_map) {
        if (idx.tag != HV_INT) hp_throw_str("Array index must be an integer");
        if (idx.u.i < 0 || (uint64_t)idx.u.i >= (uint64_t)a->len)
            hp_throw_str("Array index out of bounds");
    }
    if (hp_rc_count(&a->rc) != 1) {
        hp_throw(hp_of_str(hp_str_lit("cannot move an element from a shared collection")));
        return hp_null;
    }
    int64_t i = hp_key_index_inline(a, idx);
    if (i < 0) return hp_null;
    hp_mru_invalidate_arr(a);
    hval value = a->vals[i];
    size_t last = a->len - 1;
    if (a->is_map) {
        if (a->index) {
            hp_arr_index_del(a, (size_t)i);
            if ((size_t)i != last) hp_arr_index_update_slot(a, last, (size_t)i);
        }
        hp_val_rc_dec_inline(a->keys[i]);
    }
    if ((size_t)i != last) {
        a->vals[i] = a->vals[last];
        if (a->is_map) a->keys[i] = a->keys[last];
    }
    a->vals[last] = hp_null;
    if (a->is_map) a->keys[last] = hp_null;
    a->len = last;
    if (a->index && a->ibudget == 0)
        hp_arr_index_rebuild(a, hp_arr_index_cap_for(a->len));
    return value;
}

/* PHP-style indexing on any value: arrays/maps index normally, strings
 * return a 1-char string, null indexes to null (like PHP 8 null["]). */
hval hp_arr_get_v(hval container, hval idx) {
    if (__builtin_expect(container.tag == HV_ARR, 1)) {
        harr *a = container.u.a;
        if (__builtin_expect(!a, 0)) return hp_null;
        if (!a->is_map) {
            if (__builtin_expect(idx.tag != HV_INT, 0))
                hp_throw_str("Array index must be an integer");
            if (__builtin_expect((uint64_t)idx.u.i >= (uint64_t)a->len, 0))
                hp_throw_str("Array index out of bounds");
            return a->vals[idx.u.i];
        }
        int64_t i = hp_key_index_inline(a, idx);
        return i < 0 ? hp_null : a->vals[i];
    }
    if (container.tag == HV_STR) {
        int64_t i = hp_val_to_int(idx);
        hstr *s = container.u.s;
        if (i < 0 || !s || (uint64_t)i >= (uint64_t)s->len)
            hp_throw_str("String index out of bounds");
        return hp_of_str(hp_str_new(s->data + i, 1));
    }
    return hp_null;
}

/* element write on a value container: only arrays are mutable in place;
 * the compiler only emits this for array-typed hvals. */
hval hp_arr_set_v(hval container, hval idx, hval v) {
    if (container.tag != HV_ARR || !container.u.a) return v;
    hp_arr_set_impl(container.u.a, idx, v, false);
    return v;
}

hval hp_arr_set_take(harr *a, hval idx, hval v) {
    hp_arr_set_impl(a, idx, v, true);
    return v;
}

hval hp_arr_set_v_take(hval container, hval idx, hval v) {
    if (container.tag != HV_ARR || !container.u.a) {
        hp_val_rc_dec_inline(v);
        return v;
    }
    hp_arr_set_impl(container.u.a, idx, v, true);
    return v;
}

hval hp_arr_set_owner(harr **owner, hval idx, hval v) {
    if (__builtin_expect(!owner, 0)) return v;
    harr *a = *owner;
    if (__builtin_expect(!a || hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        *owner = a;
    }
    hp_arr_set_impl(a, idx, v, false);
    return v;
}

hval hp_arr_set_hval_owner(hval *owner, hval idx, hval v) {
    if (!owner) return v;
    if (owner->tag != HV_ARR || !owner->u.a) {
        if (owner->tag != HV_NULL) return v;
        *owner = hp_of_arr(hp_arr_new());
    }
    harr *a = owner->u.a;
    if (__builtin_expect(hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        owner->u.a = a;
    }
    hp_arr_set_impl(a, idx, v, false);
    return v;
}

hval hp_arr_set_owner_take(harr **owner, hval idx, hval v) {
    if (__builtin_expect(!owner, 0)) {
        hp_val_rc_dec_inline(v);
        return v;
    }
    harr *a = *owner;
    if (__builtin_expect(!a || hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        *owner = a;
    }
    hp_arr_set_impl(a, idx, v, true);
    return v;
}

hval hp_arr_set_hval_owner_take(hval *owner, hval idx, hval v) {
    if (!owner) {
        hp_val_rc_dec_inline(v);
        return v;
    }
    if (owner->tag != HV_ARR || !owner->u.a) {
        if (owner->tag != HV_NULL) {
            hp_val_rc_dec_inline(v);
            return v;
        }
        *owner = hp_of_arr(hp_arr_new());
    }
    harr *a = owner->u.a;
    if (__builtin_expect(hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        owner->u.a = a;
    }
    hp_arr_set_impl(a, idx, v, true);
    return v;
}

/* Update a nested array path while preserving value semantics at every
 * level. Each array on the path is detached before mutation. */
static void hp_arr_path_set(harr *a, const hval *path, size_t n, hval v) {
    if (!a || !n) return;
    if (n == 1) { hp_arr_set_impl(a, path[0], v, false); return; }
    int64_t i = hp_key_index_inline(a, path[0]);
    if (i < 0) {
        harr *created = hp_arr_new();
        hp_arr_set_impl(a, path[0], hp_of_arr(created), true);
        i = hp_key_index_inline(a, path[0]);
    }
    hval childv = a->vals[i];
    if (childv.tag != HV_ARR || !childv.u.a) {
        hp_val_rc_dec_inline(childv);
        childv = hp_of_arr(hp_arr_new());
    }
    harr *child = hp_arr_cow(childv.u.a);
    childv.u.a = child;
    hp_arr_ensure_gc(a);
    /* hp_arr_cow consumes the parent slot's old reference if it clones; the
     * returned reference is transferred directly into that slot. */
    a->vals[i] = childv;
    hp_arr_path_set(child, path + 1, n - 1, v);
}

hval hp_arr_path_set_owner_take(harr **owner, const hval *path, size_t n, hval v) {
    if (owner && n) {
        *owner = hp_arr_cow(*owner);
        hp_arr_path_set(*owner, path, n, v);
    }
    hp_val_rc_dec_inline(v);
    return v;
}

hval hp_arr_path_set_hval_owner_take(hval *owner, const hval *path, size_t n, hval v) {
    if (owner && n) {
        if (owner->tag != HV_ARR || !owner->u.a) {
            if (owner->tag != HV_NULL) {
                hp_val_rc_dec_inline(v);
                return v;
            }
            *owner = hp_of_arr(hp_arr_new());
        }
        owner->u.a = hp_arr_cow(owner->u.a);
        hp_arr_path_set(owner->u.a, path, n, v);
    }
    hp_val_rc_dec_inline(v);
    return v;
}

/* Append to an array nested under path while detaching each shared level.
 * The final array is created lazily when its path key is absent or null. */
static void hp_arr_path_push(harr *a, const hval *path, size_t n, hval v) {
    if (!a) return;
    if (!n) { hp_arr_push(a, v); return; }
    int64_t i = hp_key_index_inline(a, path[0]);
    if (i < 0) {
        harr *created = hp_arr_new();
        hp_arr_set_impl(a, path[0], hp_of_arr(created), true);
        i = hp_key_index_inline(a, path[0]);
    }
    if (i < 0) return;
    hval childv = a->vals[i];
    if (childv.tag != HV_ARR || !childv.u.a) {
        hp_val_rc_dec_inline(childv);
        childv = hp_of_arr(hp_arr_new());
    }
    harr *child = hp_arr_cow(childv.u.a);
    childv.u.a = child;
    hp_arr_ensure_gc(a);
    a->vals[i] = childv;
    hp_arr_path_push(child, path + 1, n - 1, v);
}

hval hp_arr_path_push_owner_take(harr **owner, const hval *path, size_t n, hval v) {
    if (owner) {
        *owner = hp_arr_cow(*owner);
        hp_arr_path_push(*owner, path, n, v);
    }
    hp_val_rc_dec_inline(v);
    return v;
}

hval hp_arr_path_push_hval_owner_take(hval *owner, const hval *path, size_t n, hval v) {
    if (owner) {
        if (owner->tag != HV_ARR || !owner->u.a) {
            if (owner->tag != HV_NULL) { hp_val_rc_dec_inline(v); return v; }
            *owner = hp_of_arr(hp_arr_new());
        }
        owner->u.a = hp_arr_cow(owner->u.a);
        hp_arr_path_push(owner->u.a, path, n, v);
    }
    hp_val_rc_dec_inline(v);
    return v;
}

void hp_arr_push_owner(harr **owner, hval v) {
    if (!owner) return;
    harr *a = *owner;
    if (__builtin_expect(!a || hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        *owner = a;
    }
    hp_arr_push(a, v);
}

void hp_arr_push_hval_owner(hval *owner, hval v) {
    if (!owner) return;
    if (owner->tag != HV_ARR || !owner->u.a) {
        if (owner->tag != HV_NULL) return;
        *owner = hp_of_arr(hp_arr_new());
    }
    harr *a = owner->u.a;
    if (__builtin_expect(hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        owner->u.a = a;
    }
    hp_arr_push(a, v);
}

hval hp_arr_push_owner_take(harr **owner, hval v) {
    if (!owner) { hp_val_rc_dec_inline(v); return v; }
    harr *a = *owner;
    if (__builtin_expect(!a || hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        *owner = a;
    }
    hp_arr_push_take(a, v);
    return v;
}

hval hp_arr_push_hval_owner_take(hval *owner, hval v) {
    if (!owner) { hp_val_rc_dec_inline(v); return v; }
    if (owner->tag != HV_ARR || !owner->u.a) {
        if (owner->tag != HV_NULL) { hp_val_rc_dec_inline(v); return v; }
        *owner = hp_of_arr(hp_arr_new());
    }
    harr *a = owner->u.a;
    if (__builtin_expect(hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        owner->u.a = a;
    }
    hp_arr_push_take(a, v);
    return v;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void hp_arr_set_insert_slow(harr *a, hval idx, hval v, bool take_v) {
    /* PHP semantics: arrays remember their keys. A string key or an int key
     * that does not continue the implicit 0..n sequence turns the array
     * into a keyed map ($m[1] = x keeps key 1; foreach yields it). */
    bool became_map = false;
    if (!a->is_map) {
        if (idx.tag == HV_STR || (idx.tag == HV_INT && idx.u.i != a->next_index)) {
            a->is_map = true;
            became_map = true;
        }
    }
    if (a->is_map) {
        hp_arr_ensure_keys(a);   /* a list turning into a map keeps its positions as keys */
        if (became_map && a->index) {
            /* Discard any cleared index left behind by hpbi_arr_clear */
            free(a->index);
            a->index = NULL;
            a->icap = 0;
            a->ibudget = 0;
        }
    }
    hp_arr_grow(a, a->len + 1);
    if (a->is_map) {
        if (idx.tag >= HV_STR) {
            hp_val_rc_inc_inline(idx);
            if (__builtin_expect(hp_is_gc_tag(idx.tag), 0)) hp_arr_ensure_gc(a);
        }
        a->keys[a->len] = idx;
    }
    size_t newslot = a->len;
    if (!take_v && v.tag >= HV_STR) hp_val_rc_inc_inline(v);
    if (__builtin_expect(hp_is_gc_tag(v.tag), 0)) hp_arr_ensure_gc(a);
    a->vals[newslot] = v;
    a->len = newslot + 1;
    if (a->is_map) hp_arr_index_add(a, newslot);
    if (idx.tag == HV_INT && idx.u.i >= a->next_index)
        a->next_index = idx.u.i + 1;
}

HP_ALWAYS_INLINE void hp_arr_set_impl(harr *a, hval idx, hval v, bool take_v) {
    /* Raw mutator. Owner-aware code must detach before calling this. */
    if (__builtin_expect(!a, 0)) {
        if (take_v) hp_val_rc_dec_inline(v);
        return;
    }
    if (__builtin_expect(idx.tag == HV_NULL, 0)) {
        if (take_v) hp_arr_push_take(a, v);
        else hp_arr_push(a, v);
        return;
    }
    int64_t i = hp_key_index_inline(a, idx);
    if (__builtin_expect(i >= 0, 1)) {
        if (__builtin_expect(hp_is_gc_tag(v.tag) && !a->gc, 0)) hp_arr_ensure_gc(a);
        if (!take_v && v.tag >= HV_STR) hp_val_rc_inc_inline(v);
        hval old = a->vals[i];
        a->vals[i] = v;
        if (old.tag >= HV_STR) hp_val_rc_dec_inline(old);
        return;
    }
    hp_arr_set_insert_slow(a, idx, v, take_v);
}

void hp_arr_set(harr *a, hval idx, hval v) {
    hp_arr_set_impl(a, idx, v, false);
}

double hp_arr_get_f_t(harr *a, int64_t idx) {
    if (__builtin_expect(a != NULL && !a->is_map && (uint64_t)idx < (uint64_t)a->len, 1)) {
        hval v = a->vals[idx];
        if (__builtin_expect(v.tag == HV_FLOAT, 1)) return v.u.f;
        if (v.tag == HV_INT) return (double)v.u.i;
        return hp_val_to_float(v);
    }
    if (!a) return 0.0;
    if (!a->is_map) {
        hp_throw_str("Array index out of bounds");
    }
    int64_t i = hp_key_index_inline(a, hp_of_int(idx));
    if (i < 0) return 0.0;
    hval v = a->vals[i];
    if (v.tag == HV_FLOAT) return v.u.f;
    if (v.tag == HV_INT) return (double)v.u.i;
    return hp_val_to_float(v);
}

void hp_arr_set_f_t(harr *a, int64_t idx, double v) {
    if (__builtin_expect(a != NULL && !a->is_map && (uint64_t)idx < (uint64_t)a->len, 1)) {
        hval *slot = &a->vals[idx];
        if (__builtin_expect(slot->tag >= HV_STR, 0)) {
            hp_val_rc_dec_inline(*slot);
        }
        slot->tag = HV_FLOAT;
        slot->u.f = v;
        return;
    }
    if (!a) return;
    hp_arr_set_impl(a, hp_of_int(idx), hp_of_float(v), false);
}

void hp_arr_set_owner_f_t(harr **owner, int64_t idx, double v) {
    if (__builtin_expect(!owner, 0)) return;
    harr *a = *owner;
    if (__builtin_expect(!a || hp_rc_count(&a->rc) > 1, 0)) {
        a = hp_arr_cow(a);
        *owner = a;
    }
    if (__builtin_expect(!a->is_map && (uint64_t)idx < (uint64_t)a->len, 1)) {
        hval *slot = &a->vals[idx];
        if (__builtin_expect(slot->tag >= HV_STR, 0)) {
            hp_val_rc_dec_inline(*slot);
        }
        slot->tag = HV_FLOAT;
        slot->u.f = v;
        return;
    }
    hp_arr_set_impl(a, hp_of_int(idx), hp_of_float(v), false);
}

bool hp_arr_has(harr *a, hval key) {
    if (!a) return false;
    return hp_key_index(a, key) >= 0;
}

int64_t hp_arr_len(harr *a) { return a ? (int64_t)a->len : 0; }

harr *hp_arr_slice(harr *a, int64_t start, int64_t end) {
    harr *r = hp_arr_new();
    if (!a) return r;
    start = norm_index(start, a->len);
    if (end < 0) end += (int64_t)a->len;
    if ((size_t)end > a->len) end = (int64_t)a->len;
    for (int64_t i = start; i < end; i++)
        hp_arr_push(r, a->vals[i]);
    return r;
}

harr *hp_arr_keys(harr *a) {
    harr *r = hp_arr_new();
    if (!a) return r;
    for (size_t i = 0; i < a->len; i++)
        hp_arr_push(r, a->is_map ? a->keys[i] : hp_of_int((int64_t)i));
    return r;
}

harr *hp_arr_values(harr *a) {
    harr *r = hp_arr_new();
    if (!a) return r;
    for (size_t i = 0; i < a->len; i++)
        hp_arr_push(r, a->vals[i]);
    return r;
}

harr *hp_arr_merge(harr *a, harr *b) {
    harr *r = hp_arr_clone(a ? a : hp_null_arr());
    if (!b) return r;
    for (size_t i = 0; i < b->len; i++) {
        if (b->is_map && b->keys[i].tag == HV_STR)
            hp_arr_set(r, b->keys[i], b->vals[i]);
        else
            hp_arr_push(r, b->vals[i]);
    }
    return r;
}

harr *hp_arr_reverse(harr *a) {
    harr *r = hp_arr_new();
    if (!a) return r;
    for (size_t i = a->len; i > 0; i--)
        hp_arr_push(r, a->vals[i - 1]);
    return r;
}

bool hp_arr_in(harr *a, hval v) {
    if (!a) return false;
    for (size_t i = 0; i < a->len; i++)
        if (hp_val_eq(a->vals[i], v)) return true;
    return false;
}

static int hp_sort_cmp(const void *pa, const void *pb) {
    hval a = *(const hval *)pa, b = *(const hval *)pb;
    return (int)hp_val_cmp(a, b);
}

harr *hp_arr_sort(harr *a) {
    harr *r = hp_arr_clone(a ? a : hp_null_arr());
    qsort(r->vals, r->len, sizeof(hval), hp_sort_cmp);
    return r;
}

harr *hp_arr_rsort(harr *a) {
    harr *r = hp_arr_sort(a);
    hp_arr_reverse(r);
    return r;
}

harr *hp_map_sort_by_key(harr *a) {
    harr *r = hp_arr_clone(a ? a : hp_null_arr());
    /* simple insertion sort by key */
    for (size_t i = 1; i < r->len; i++) {
        hval kv = r->keys[i], vv = r->vals[i];
        size_t j = i;
        while (j > 0 && hp_val_cmp(r->keys[j - 1], kv) > 0) {
            r->keys[j] = r->keys[j - 1];
            r->vals[j] = r->vals[j - 1];
            j--;
        }
        r->keys[j] = kv;
        r->vals[j] = vv;
    }
    return r;
}

hval hp_arr_sum(harr *a) {
    if (__builtin_expect(!a || a->len == 0, 0)) return hp_of_int(0);
    size_t n = a->len;
    const hval *vals = a->vals;
    int64_t isum = 0;
    size_t i = 0;
    for (; i < n; i++) {
        if (__builtin_expect(vals[i].tag != HV_INT, 0)) break;
        int64_t next;
        if (__builtin_expect(__builtin_add_overflow(isum, vals[i].u.i, &next), 0)) break;
        isum = next;
    }
    if (__builtin_expect(i == n, 1)) return hp_of_int(isum);
    bool anyf = false;
    double sum = (double)isum;
    for (; i < n; i++) {
        if (vals[i].tag == HV_FLOAT) anyf = true;
        sum += hp_val_to_float(vals[i]);
        int64_t v = hp_val_to_int(vals[i]);
        if (!anyf && ((v > 0 && isum > INT64_MAX - v) ||
                      (v < 0 && isum < INT64_MIN - v)))
            anyf = true;
        if (!anyf) isum += v;
    }
    return anyf ? hp_of_float(sum) : hp_of_int(isum);
}

harr *hp_arr_unique(harr *a) {
    harr *r = hp_arr_new();
    if (!a) return r;
    for (size_t i = 0; i < a->len; i++)
        if (!hp_arr_in(r, a->vals[i])) hp_arr_push(r, a->vals[i]);
    return r;
}

harr *hp_range(int64_t lo, int64_t hi) {
    harr *a = hp_arr_new();
    if (lo <= hi)
        for (int64_t i = lo; i <= hi; i++) hp_arr_push(a, hp_of_int(i));
    else
        for (int64_t i = lo; i >= hi; i--) hp_arr_push(a, hp_of_int(i));
    return a;
}

void hp_arr_free(harr *a) {
    if (!a) return;
    hp_mru_invalidate_arr(a);
    if (__builtin_expect(a->gc != NULL, 0)) hp_gc_unregister(&a->gc);
    size_t len = a->len;
    hval *vals = a->vals;
    if (__builtin_expect(!a->is_map, 1)) {
        if (__builtin_expect(len > 0, 1)) {
            hp_gc_drop_depth++;
            for (size_t i = 0; i < len; i++) {
                hval v = vals[i];
                if (__builtin_expect(v.tag >= HV_STR, 0)) hp_val_rc_dec_inline(v);
            }
            hp_gc_drop_depth--;
        }
    } else {
        hp_gc_drop_depth++;
        hval *keys = a->keys;
        for (size_t i = 0; i < len; i++) {
            hval v = vals[i];
            if (v.tag >= HV_STR) hp_val_rc_dec_inline(v);
            if (keys) {
                hval k = keys[i];
                if (k.tag >= HV_STR) hp_val_rc_dec_inline(k);
            }
        }
        hp_gc_drop_depth--;
        if (keys) hp_hval_buf_free(keys, a->cap);
        if (a->index) free(a->index);
    }
    hp_hval_buf_free(vals, a->cap);
    hp_fl_push(&hp_fl.harr_fl, a, HP_FL_CAP_HARR);
}

static inline void hp_arr_release_cow_owner(harr *a) {
    hp_gc_lock();
    uint32_t old = hp_rc_release(&a->rc);
    if (old == 1) hp_arr_free(a);
    else if (old != 0 && old != UINT32_MAX) hp_gc_candidate(a->gc);
    hp_gc_unlock();
}

/* COW: the runtime shares arrays on assignment; writes go through
 * hp_arr_cow which clones when more than one owner exists. Ownership is
 * tracked by the compiler: values assigned by-value share, explicit
 * hp_arr_cow marks the write. In generated code, every mutating call
 * routes through hp_arr_cow first. */
harr *hp_arr_cow(harr *a) {
    if (!a) return hp_arr_new();
    if (hp_rc_count(&a->rc) > 1) {
        harr *r = hp_arr_clone(a);
        r->rc = 1;
        hp_arr_release_cow_owner(a);
        return r;
    }
    return a;
}

/* ---------------- foreach ---------------- */
hp_foreach_ctx hp_arr_iter(harr *a) {
    hp_foreach_ctx c = { .a = a, .pos = 0, .i = 0, .is_str = false };
    return c;
}
hp_foreach_ctx hp_map_iter(harr *a) { return hp_arr_iter(a); }

/* foreach over a dynamically typed value (untyped property, mixed param):
 * arrays/strings iterate, anything else is a catchable error, like PHP. */
hp_foreach_ctx hp_val_iter(hval v) {
    switch (v.tag) {
    case HV_ARR: return hp_arr_iter(v.u.a);
    case HV_STR: return hp_str_iter(v.u.s);
    case HV_NULL: return hp_arr_iter(hp_null_arr());
    default: {
        hstr *msg = hp_str_concat2(hp_str_lit("foreach: cannot iterate "),
                                   hp_str_lit(hp_kind_name(v.tag)));
        hp_throw(hp_of_str(msg));
        return hp_arr_iter(hp_null_arr());
    }
    }
}
hp_foreach_ctx hp_str_iter(hstr *s) {
    hp_foreach_ctx c = { .a = NULL, .s = s, .pos = 0, .i = 0, .is_str = true };
    return c;
}
hval hpv_tmp = { HV_NULL, { 0 } };

bool hp_foreach_next(hp_foreach_ctx *ctx, hval *out) {
    if (ctx->is_str) {
        if (!ctx->s || ctx->pos >= ctx->s->len) return false;
        *out = hp_of_str(hp_str_new(ctx->s->data + ctx->pos, 1));
        ctx->k = hp_of_int((int64_t)ctx->pos);
        ctx->pos++;
        ctx->i = (int64_t)ctx->pos;
        return true;
    }
    if (!ctx->a || ctx->pos >= ctx->a->len) return false;
    *out = ctx->a->vals[ctx->pos];
    ctx->k = ctx->a->is_map ? ctx->a->keys[ctx->pos] : hp_of_int((int64_t)ctx->pos);
    ctx->i = (int64_t)ctx->pos;
    ctx->pos++;
    return true;
}

/* ---------------- dynamic operators ---------------- */
static bool hp_num_like(hval v); /* defined below */

hval hp_add(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1))
        return hp_of_int(hp_i64_add_wrap(a.u.i, b.u.i));
    if (a.tag == HV_ARR && b.tag == HV_ARR) return hp_of_arr(hp_arr_merge(a.u.a, b.u.a));
    if (a.tag == HV_STR || b.tag == HV_STR) {
        /* PHP numeric-string arithmetic: "1" + "2" is 3, "1.5" + 1 is 2.5.
         * A non-numeric string has no numeric meaning, so we stay friendly
         * and concatenate ('.' is the real concatenation operator). */
        if (hp_num_like(a) && hp_num_like(b)) {
            double da = hp_val_to_float(a), db = hp_val_to_float(b);
            if (a.tag != HV_FLOAT && b.tag != HV_FLOAT &&
                da == (double)(int64_t)da && db == (double)(int64_t)db)
                return hp_of_int(hp_i64_add_wrap((int64_t)da, (int64_t)db));
            return hp_of_float(da + db);
        }
        return hp_of_str(hp_str_join_v(a, b));
    }
    if (a.tag == HV_FLOAT || b.tag == HV_FLOAT)
        return hp_of_float(hp_val_to_float(a) + hp_val_to_float(b));
    return hp_of_int(hp_i64_add_wrap(hp_val_to_int(a), hp_val_to_int(b)));
}

hval hp_sub(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1))
        return hp_of_int(hp_i64_sub_wrap(a.u.i, b.u.i));
    if (a.tag == HV_FLOAT || b.tag == HV_FLOAT)
        return hp_of_float(hp_val_to_float(a) - hp_val_to_float(b));
    return hp_of_int(hp_i64_sub_wrap(hp_val_to_int(a), hp_val_to_int(b)));
}

hval hp_mul(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1))
        return hp_of_int(hp_i64_mul_wrap(a.u.i, b.u.i));
    if (a.tag == HV_FLOAT || b.tag == HV_FLOAT)
        return hp_of_float(hp_val_to_float(a) * hp_val_to_float(b));
    return hp_of_int(hp_i64_mul_wrap(hp_val_to_int(a), hp_val_to_int(b)));
}

hval hp_divv(hval a, hval b) {
    double d = hp_val_to_float(b);
    if (d == 0.0) hp_throw_str("Division by zero");
    return hp_of_float(hp_val_to_float(a) / d);
}

bool hp_streq(hval a, hval b) { return hp_val_eq(a, b); }

/* === : identity. Both the tag and the value must match — no bool/int/str
 * coercion. Two different tags are never equal (PHP 8 semantics). */
static bool hp_ident_eq_r(hval a, hval b, int depth);

bool hp_ident_eq(hval a, hval b) {
    if (a.tag != b.tag) return false;
    switch (a.tag) {
    case HV_NULL: return true;
    case HV_BOOL: return a.u.b == b.u.b;
    case HV_INT: return a.u.i == b.u.i;
    case HV_FLOAT: return a.u.f == b.u.f;
    case HV_STR: return hp_str_eq_inline(a.u.s, b.u.s);
    case HV_ARR: return hp_ident_eq_r(a, b, 0);
    default: return a.u.p == b.u.p;
    }
}

static bool hp_ident_eq_r(hval a, hval b, int depth) {
    if (a.tag != b.tag) return false;
    switch (a.tag) {
    case HV_NULL: return true;
    case HV_BOOL: return a.u.b == b.u.b;
    case HV_INT: return a.u.i == b.u.i;
    case HV_FLOAT: return a.u.f == b.u.f;
    case HV_STR: return hp_str_eq(a.u.s, b.u.s);
    case HV_ARR:
        /* PHP 8 ===: same key/value pairs, same order, same types */
        if (a.u.a == b.u.a) return true;
        if (!a.u.a || !b.u.a) return false;
        if (a.u.a->len != b.u.a->len) return false;
        if (a.u.a->is_map != b.u.a->is_map) return false;
        if (depth > 64) return false;   /* cycles: give up conservatively */
        for (size_t i = 0; i < a.u.a->len; i++) {
            if (a.u.a->keys && b.u.a->keys) {
                if (!hp_ident_eq_r(a.u.a->keys[i], b.u.a->keys[i], depth + 1))
                    return false;
            } else if (a.u.a->keys || b.u.a->keys) {
                return false;
            }
            if (!hp_ident_eq_r(a.u.a->vals[i], b.u.a->vals[i], depth + 1))
                return false;
        }
        return true;
    default: return a.u.p == b.u.p;       /* objects/closures by identity */
    }
}
static bool hp_num_like(hval v) {
    return v.tag == HV_INT || v.tag == HV_FLOAT || v.tag == HV_BOOL ||
           (v.tag == HV_STR && hp_str_is_numeric(v.u.s));
}

bool hp_lt(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1)) return a.u.i < b.u.i;
    return hp_val_cmp(a, b) < 0;
}
bool hp_gt(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1)) return a.u.i > b.u.i;
    return hp_val_cmp(a, b) > 0;
}
bool hp_le(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1)) return a.u.i <= b.u.i;
    return hp_val_cmp(a, b) <= 0;
}
bool hp_ge(hval a, hval b) {
    if (__builtin_expect(a.tag == HV_INT && b.tag == HV_INT, 1)) return a.u.i >= b.u.i;
    return hp_val_cmp(a, b) >= 0;
}
int64_t hp_cmp(hval a, hval b) { return hp_val_cmp(a, b); }

int64_t hp_mod(int64_t a, int64_t b) {
    if (b == 0) hp_throw_str("Modulo by zero");
    if (a == INT64_MIN && b == -1) return 0;
    return a % b;
}

int64_t hp_pow_i(int64_t a, int64_t b) {
    if (b < 0) return 0; /* PHP: 2 ** -1 is float; ints truncate to 0 */
    uint64_t r = 1, base = (uint64_t)a;
    while (b) {
        if (b & 1) r *= base;
        base *= base;
        b >>= 1;
    }
    return hp_i64_from_u(r);
}

hval hp_powv(hval a, hval b) {
    if (a.tag == HV_INT && b.tag == HV_INT && b.u.i >= 0) {
        uint64_t r = 1, base = (uint64_t)a.u.i;
        int64_t e = b.u.i;
        while (e) {
            if (e & 1) r *= base;
            base *= base;
            e >>= 1;
        }
        return hp_of_int(hp_i64_from_u(r));
    }
    return hp_of_float(pow(hp_val_to_float(a), hp_val_to_float(b)));
}

hval hp_nullcoal(hval a, hval b) {
    if (a.tag == HV_NULL) return b;
    return a;
}

/* match ($x) { "a" => ... } compares with ===, the way PHP 8 does: match is
 * strict, only `switch`/`==` is loose. So `match(0.0) { 0 => ... }` takes the
 * default arm, and a pattern can only ever be taken by a value of its own
 * type - which is what lets the checker narrow the subject inside an arm. */
hval hp_match_any(hval subj, hval *pats, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (hp_ident_eq(subj, pats[i])) return hp_of_bool(true);
    return hp_of_bool(false);
}

hval hp_match_no_default(void) {
    hp_throw_str("UnhandledMatchError");
    return hp_null;
}

/* hp_div is a static inline in hphp_rt.h so gcc can fold away the
 * zero-check for literal divisors and vectorize loops like hand-written C */

/* ---------------- exceptions ---------------- */
/* Thread-local: every spawned worker thread gets its own exception state
 * and closure environment (see hphp_thr.c), so workers can throw/catch and
 * use captured variables without racing the main thread. */
HP_THREAD_QUAL hp_try_frame *hp_cur_try = NULL;
HP_THREAD_QUAL hval hp_exception = { HV_NULL, { 0 } };

typedef struct hp_cleanup_node {
    void *slot;
    HKind kind;
    unsigned mode; /* 0=hval, 1=pointer, 2=by-reference box */
} hp_cleanup_node;
static HP_THREAD_QUAL hp_cleanup_node *hp_cleanups;
HP_THREAD_QUAL size_t hp_cleanup_len;
static HP_THREAD_QUAL size_t hp_cleanup_cap;


static void hp_cleanup_register(void *slot, HKind kind, unsigned mode) {
    if (hp_cleanup_len == hp_cleanup_cap) {
        size_t cap = hp_cleanup_cap ? hp_cleanup_cap * 2 : 128;
        hp_cleanup_node *nodes = (hp_cleanup_node *)realloc(hp_cleanups, cap * sizeof(*nodes));
        if (!nodes) { fprintf(stderr, "Fatal error: out of memory\n"); exit(255); }
        hp_cleanups = nodes;
        hp_cleanup_cap = cap;
    }
    hp_cleanup_node *n = &hp_cleanups[hp_cleanup_len++];
    n->slot = slot;
    n->kind = kind;
    n->mode = mode;
}

void hp_cleanup_register_hval(hval *slot) { hp_cleanup_register(slot, HV_NULL, 0); }
void hp_cleanup_register_ptr(void **slot, HKind kind) { hp_cleanup_register(slot, kind, 1); }
void hp_cleanup_register_box(hval **slot) { hp_cleanup_register(slot, HV_NULL, 2); }
void hp_cleanup_register_region(hp_region *region) {
    hp_cleanup_register((void *)region, HV_NULL, 3);
}

void hp_cleanup_pop_to_slow(void *mark) {
    size_t target = (size_t)(uintptr_t)mark;
    if (target > hp_cleanup_len) target = 0;
    while (hp_cleanup_len > target) {
        hp_cleanup_node *n = &hp_cleanups[--hp_cleanup_len];
        unsigned mode = n->mode;
        if (__builtin_expect(mode == 3, 0)) {
            hp_region_end((hp_region *)n->slot);
            continue;
        }
        if (mode == 0) {
            hval *slot = (hval *)n->slot;
            hval value = *slot;
            *slot = hp_null;
            if (value.tag >= HV_STR) hp_val_rc_dec_inline(value);
        } else {
            HKind kind = n->kind;
            void *value = NULL;
            memcpy(&value, n->slot, sizeof(value));
            memset(n->slot, 0, sizeof(value));
            if (__builtin_expect(!value, 0)) continue;
            if (__builtin_expect(mode == 2, 0)) {
                hp_box_free((hval *)value);
            } else {
                hval hvv = hp_null;
                switch (kind) {
                case HV_STR: hvv = hp_of_str((hstr *)value); break;
                case HV_ARR: hvv = hp_of_arr((harr *)value); break;
                case HV_CLO: hvv = hp_of_clo((hclosure *)value); break;
                case HV_OBJ: hvv = hp_of_ptr(value); break;
                default: break;
                }
                hp_val_rc_dec_inline(hvv);
            }
        }
    }
}

int hp_loc;
const hp_srcloc *hp_loc_table;
int hp_loc_count;

/* Line `line` of `file` (1-based) into buf, without the newline; 0 if absent. */
static int hp_read_src_line(const char *file, unsigned line, char *buf, size_t cap) {
    FILE *f = fopen(file, "rb");
    if (!f) return 0;
    unsigned cur = 1;
    size_t n = 0;
    int c, found = 0;
    while ((c = fgetc(f)) != EOF) {
        if (cur == line) {
            found = 1;
            if (c == '\n') break;
            if (c != '\r' && n + 1 < cap) buf[n++] = (char)c;
        } else if (c == '\n' && ++cur > line) {
            break;
        }
    }
    fclose(f);
    buf[n] = 0;
    return found;
}

/* An uncaught exception or runtime error, in the compiler's diagnostic
 * format: "error: msg", "--> file:line:col", the source line and a caret.
 * Without a terminal: one "file:line:col: error: msg" line, like hphp check. */
static void hp_report_uncaught(const char *msg, size_t len) {
    fflush(stdout);
    const hp_srcloc *at = (hp_loc_table && hp_loc > 0 && hp_loc < hp_loc_count)
        ? &hp_loc_table[hp_loc] : NULL;
    int tty = 0;
#ifdef _WIN32
    {
        HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
        DWORD mode;
        if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode))
            tty = SetConsoleMode(h, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */) != 0;
    }
#else
    tty = isatty(2);
#endif
    if (getenv("NO_COLOR")) tty = 0;
    const char *red = tty ? "\033[1;31m" : "", *bold = tty ? "\033[1m" : "";
    const char *blue = tty ? "\033[1;34m" : "", *reset = tty ? "\033[0m" : "";
    if (at && !tty) {
        fprintf(stderr, "%s:%u:%u: error: Uncaught exception: %.*s\n",
                at->file, at->line, at->col, (int)len, msg);
        return;
    }
    fprintf(stderr, "%serror%s%s: Uncaught exception: %.*s%s\n",
            red, reset, bold, (int)len, msg, reset);
    if (!at) return;
    char src[512];
    int have = hp_read_src_line(at->file, at->line, src, sizeof src);
    int w = snprintf(NULL, 0, "%u", at->line);
    fprintf(stderr, "%*s%s-->%s %s:%u:%u\n", w, "", blue, reset, at->file, at->line, at->col);
    if (!have) return;
    fprintf(stderr, "%*s %s|%s\n", w, "", blue, reset);
    fprintf(stderr, "%s%*u |%s ", blue, w, at->line, reset);
    for (const char *p = src; *p; p++) {
        if (*p == '\t') fputs("    ", stderr);
        else fputc(*p, stderr);
    }
    fputc('\n', stderr);
    fprintf(stderr, "%*s %s|%s ", w, "", blue, reset);
    unsigned pad = 0;
    for (unsigned i = 0; i + 1 < at->col && src[i]; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '\t') pad += 4;
        else if ((c & 0xC0) != 0x80) pad++;
    }
    for (unsigned i = 0; i < pad; i++) fputc(' ', stderr);
    fprintf(stderr, "%s^%s\n", red, reset);
}

void hp_throw(hval v) {
    /* Takes one owned value; generated throws retain borrowed expressions. */
    hp_val_rc_dec(hp_exception);
    hp_exception = v;
    if (!hp_cur_try) {
        hstr *m = hp_val_to_str(hp_exception);
        hp_report_uncaught(m->data, m->len);
        hp_cleanup_pop_to(NULL);
        exit(255);
    }
    hp_cur_try->caught = false;
    hp_try_frame *f = hp_cur_try;
    hp_cleanup_pop_to(f->cleanup_mark);
    longjmp(f->jmp, 1);
}

void hp_throw_str(const char *msg) {
    hp_throw(hp_of_str(hp_str_cstr(msg)));
}

hstr *hp_exception_msg(void) {
    hstr *s = hp_val_to_str(hp_exception);
    if (hp_exception.tag == HV_STR && s) hp_rc_inc(&s->rc);
    return s;
}

void hp_try_push(hp_try_frame *f) {
    f->caught = false;
    f->prev = hp_cur_try;
    f->cleanup_mark = hp_cleanup_mark();
    hp_cur_try = f;
}

void hp_try_pop(hp_try_frame *f) {
    if (hp_cur_try == f) hp_cur_try = f->prev;
}

/* The ONLY setjmp in generated programs lives here (Lua/CPython pattern).
 * Runs the try body; on a throw, runs the catch handler. A handler that
 * returns a non-null hval signals "not handled": we hand the exception back
 * to the call site, which runs its finally block and only then rethrows. */
hval hp_try_run(hp_try_fn body_fn, hp_try_fn catch_fn, void *env) {
    hp_try_frame fr, hfr;
    hp_try_push(&fr);
    if (setjmp(fr.jmp) == 0) {
        hval r = body_fn(env, hp_null);
        hp_try_pop(&fr);
        return r; /* body completion (normally hp_null) */
    }
    hp_try_pop(&fr);
    /* The handler runs under its OWN frame: a throw raised inside catch (a
     * bare rethrow or a fresh exception) lands back here instead of unwinding
     * past this try statement — otherwise the caller's finally block would be
     * skipped. We then hand the exception back (non-null), and the call site
     * runs finally before propagating. */
    hp_try_push(&hfr);
    if (setjmp(hfr.jmp) == 0) {
        hval r = catch_fn(env, hp_exception);
        hp_try_pop(&hfr);
        if (r.tag == HV_NULL) {
            hp_val_rc_dec(hp_exception);
            hp_exception = hp_null;
        } else if (r.tag == hp_exception.tag && r.u.p == hp_exception.u.p) {
            /* Unhandled exception result takes over the TLS owner's ref. */
            hp_exception = hp_null;
        }
        return r; /* hp_null = handled; else rethrow */
    }
    hp_try_pop(&hfr);
    hval rethrown = hp_exception;
    hp_exception = hp_null;
    return rethrown; /* handler threw: caller runs finally, then rethrows */
}

/* ---------------- closures ---------------- */
HP_THREAD_QUAL void *hp_cur_env = NULL;

void *hp_closure_env(void) { return hp_cur_env; }

hclosure *hpclosure_new(void *env, size_t envsz, void *fn,
                        void (*drop_env)(void *), void (*trace_env)(void *)) {
    hclosure *c = hp_alloc(sizeof(hclosure) + envsz);
    c->fn = (hfn_t)fn;
    c->rc = 1;
    c->envsz = envsz;
    c->drop_env = drop_env;
    c->trace_env = trace_env;
    if (env && envsz) memcpy((char *)c + sizeof(hclosure), env, envsz);
    hp_gc_register(c, &c->rc, &c->gc, hp_gc_trace_closure,
                   hp_gc_clear_closure, hp_gc_destroy_closure);
    return c;
}

void hpclosure_free(hclosure *c) {
    if (!c) return;
    hp_gc_unregister(&c->gc);
    hp_gc_drop_depth++;
    if (c->drop_env) c->drop_env((char *)c + sizeof(hclosure));
    free(c);
    hp_gc_drop_depth--;
}

hval hp_of_clo(hclosure *c) {
    hval v = { HV_CLO, { .p = c } };
    return v;
}

/* The closure trampoline: closure impls have C signature hval(void*).
 * We build a real call via a union-free double-cast through a function
 * pointer of the exact impl type (hval (*)(void*)). Args travel through a
 * heap hval array whose data pointer becomes the impl's single argument. */
typedef hval (*hclo_impl_t)(void *);

hval hp_closure_call_arr(hclosure *c, hval *args, int nargs) {
    if (!c) return hp_null;
    harr *aa = hp_arr_new();
    void *mark = hp_cleanup_mark();
    hp_cleanup_register_ptr((void **)&aa, HV_ARR);
    for (int i = 0; i < nargs; i++) hp_arr_push_take(aa, args[i]);
    void *saved = hp_cur_env;
    hp_cur_env = (char *)c + sizeof(hclosure);
    hclo_impl_t fn = (hclo_impl_t)c->fn;
    hval r = fn(aa->vals);   /* hval* data of the packed args */
    hp_cur_env = saved;
    hp_cleanup_pop_to(mark);
    return r;
}

hval hp_closure_call(hclosure *c, int nargs, const hval *args) {
    return hp_closure_call_arr(c, (hval *)args, nargs);
}

/* ---------------- smart pointers / objects ---------------- */
/* Literal strings have a saturated count and are process-lifetime values.
 * Mutable strings and arrays start at one. Arrays own their entries once the
 * compiler's ownership-aware container API is used. */
HP_ALWAYS_INLINE void hp_val_rc_inc_inline(hval v) {
    if (v.tag < HV_STR) return;
    if (v.tag == HV_STR) {
        if (v.u.s) hp_rc_retain(&v.u.s->rc);
        return;
    }
    hp_gc_lock();
    switch (v.tag) {
    case HV_ARR: if (v.u.a) hp_rc_retain(&v.u.a->rc); break;
    case HV_CLO: if (v.u.c) hp_rc_retain(&v.u.c->rc); break;
    case HV_OBJ: if (v.u.p) hp_rc_retain(&((hobj *)v.u.p)->rc); break;
    default: break;
    }
    hp_gc_unlock();
}

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
static void hp_val_rc_dec_slow(hval v) {
    if (v.tag == HV_STR) {
        if (v.u.s && hp_rc_release(&v.u.s->rc) == 1) hp_str_free(v.u.s);
        return;
    }
    hp_gc_lock();
    switch (v.tag) {
    case HV_ARR:
        if (v.u.a) {
            uint32_t old = hp_rc_release(&v.u.a->rc);
            if (old == 1) hp_arr_free(v.u.a);
            else if (old != 0 && old != UINT32_MAX && v.u.a->gc)
                hp_gc_candidate(v.u.a->gc);
        }
        break;
    case HV_CLO:
        if (v.u.c) {
            uint32_t old = hp_rc_release(&v.u.c->rc);
            if (old == 1) hpclosure_free(v.u.c);
            else if (old != 0 && old != UINT32_MAX && v.u.c->gc)
                hp_gc_candidate(v.u.c->gc);
        }
        break;
    case HV_OBJ: hp_rc_dec(v.u.p); break;
    default: break;
    }
    hp_gc_unlock();
}

HP_ALWAYS_INLINE void hp_val_rc_dec_inline(hval v) {
    if (__builtin_expect(v.tag < HV_STR, 1)) return;
#ifdef HP_RUNTIME_NO_THREADS
    if (v.tag == HV_OBJ) {
        hobj *h = (hobj *)v.u.p;
        if (h) {
            uint32_t old = h->rc;
            if (__builtin_expect(old != 0 && old != UINT32_MAX, 1)) {
                h->rc = old - 1;
                if (__builtin_expect(old == 1, 1)) hp_obj_destroy_zero_rc(h);
                else hp_rc_dec_shared_gc_locked(h);
            }
        }
        return;
    }
    if (v.tag == HV_STR) {
        hstr *s = v.u.s;
        if (s) {
            uint32_t old = s->rc;
            if (old != 0 && old != UINT32_MAX) {
                s->rc = old - 1;
                if (old == 1) hp_str_free_inline(s);
            }
        }
        return;
    }
    if (v.tag == HV_ARR) {
        harr *a = v.u.a;
        if (a) {
            uint32_t old = a->rc;
            if (old != 0 && old != UINT32_MAX) {
                a->rc = old - 1;
                if (old == 1) hp_arr_free(a);
                else if (__builtin_expect(a->gc != NULL, 0))
                    hp_gc_candidate(a->gc);
            }
        }
        return;
    }
#endif
    hp_val_rc_dec_slow(v);
}

void hp_val_free(hval v) { hp_val_rc_dec_inline(v); }

void hp_val_rc_inc(hval v) { hp_val_rc_inc_inline(v); }

void hp_val_rc_dec(hval v) { hp_val_rc_dec_inline(v); }

static void hp_weak_unlink(hp_weak_ref *weak) {
    if (!weak || !weak->prev) return;
    *weak->prev = weak->next;
    if (weak->next) weak->next->prev = weak->prev;
    weak->target = NULL;
    weak->next = NULL;
    weak->prev = NULL;
}

hval hp_weak_assign(hp_weak_ref **slot, hval value) {
    if (!slot) return value;
    hobj *target = value.tag == HV_OBJ ? (hobj *)value.u.p : NULL;
    hp_weak_ref *weak = *slot;
    if (weak && weak->target == target) return value;
    if (weak) hp_weak_unlink(weak);
    if (!target) {
        free(weak);
        *slot = NULL;
        return value;
    }
    if (!weak) weak = (hp_weak_ref *)calloc(1, sizeof(*weak));
    if (!weak) { *slot = NULL; return value; }
    weak->target = target;
    weak->next = target->weak_refs;
    weak->prev = &target->weak_refs;
    if (weak->next) weak->next->prev = &weak->next;
    target->weak_refs = weak;
    *slot = weak;
    return value;
}

hval hp_weak_get(const hp_weak_ref *weak) {
    hp_gc_collect_now(weak ? weak->target : NULL);
    return hp_of_ptr(weak ? weak->target : NULL);
}

void hp_weak_free(hp_weak_ref *weak) {
    if (!weak) return;
    hp_weak_unlink(weak);
    free(weak);
}

void hp_weak_invalidate(hobj *object) {
    if (!object) return;
    hp_weak_ref *weak = object->weak_refs;
    object->weak_refs = NULL;
    while (weak) {
        hp_weak_ref *next = weak->next;
        weak->target = NULL;
        weak->next = NULL;
        weak->prev = NULL;
        weak = next;
    }
}

hval hp_assign_hval(hval *slot, hval value, bool retain_value) {
    if (__builtin_expect(!slot, 0)) return value;
    hval old = *slot;
    if (__builtin_expect(value.tag < HV_STR && old.tag < HV_STR, 1)) {
        *slot = value;
        return value;
    }
    if (retain_value && value.tag >= HV_STR) hp_val_rc_inc_inline(value);
    *slot = value;
    if (old.tag >= HV_STR) hp_val_rc_dec_inline(old);
    return value;
}

void *hp_assign_ptr(void **slot, void *value, HKind kind, bool retain_value) {
    if (__builtin_expect(!slot, 0)) return value;
    if (__builtin_expect(kind == HV_STR, 1)) {
        hstr *next = (hstr *)value;
        hstr *old = (hstr *)*slot;
        if (retain_value && next) hp_rc_retain(&next->rc);
        *slot = value;
        if (old && hp_rc_release(&old->rc) == 1) hp_str_free_inline(old);
        return value;
    }
    hval next = hp_null, old = hp_null;
    switch (kind) {
    case HV_ARR: next = hp_of_arr((harr *)value); old = hp_of_arr((harr *)*slot); break;
    case HV_CLO: next = hp_of_clo((hclosure *)value); old = hp_of_clo((hclosure *)*slot); break;
    case HV_OBJ: next = hp_of_ptr(value); old = hp_of_ptr(*slot); break;
    default: *slot = value; return value;
    }
    if (retain_value) hp_val_rc_inc_inline(next);
    *slot = value;
    hp_val_rc_dec_inline(old);
    return value;
}

hval hp_arg_keep_hval(hval value, bool retain_value) {
    if (retain_value && value.tag >= HV_STR) hp_val_rc_inc_inline(value);
    return value;
}

void *hp_arg_keep_ptr(void *value, HKind kind, bool retain_value) {
    if (retain_value && value) {
        if (__builtin_expect(kind == HV_OBJ, 1)) {
            hp_gc_lock();
            hp_rc_retain(&((hobj *)value)->rc);
            hp_gc_unlock();
        } else if (kind == HV_STR) {
            hp_rc_retain(&((hstr *)value)->rc);
        } else if (kind == HV_ARR) {
            hp_gc_lock();
            hp_rc_retain(&((harr *)value)->rc);
            hp_gc_unlock();
        } else if (kind == HV_CLO) {
            hp_gc_lock();
            hp_rc_retain(&((hclosure *)value)->rc);
            hp_gc_unlock();
        }
    }
    return value;
}

/* ---------------- lifecycle ---------------- */
static bool hp_inited = false;
typedef struct { uint32_t rc; hval value; } hp_box_layout;
hval *hp_box_new(void) {
    hp_box_layout *box = (hp_box_layout *)malloc(sizeof(hp_box_layout));
    if (!box) return NULL;
    box->rc = 1;
    box->value = hp_null;
    return &box->value;
}

void hp_box_retain(hval *b) {
    if (!b) return;
    hp_box_layout *box = (hp_box_layout *)((char *)b - offsetof(hp_box_layout, value));
    if (box->rc != UINT32_MAX) ++box->rc;
}

void hp_box_free(hval *b) {
    if (!b) return;
    hp_box_layout *box = (hp_box_layout *)((char *)b - offsetof(hp_box_layout, value));
    if (!box->rc || box->rc == UINT32_MAX) return;
    if (--box->rc == 0) {
        hp_val_rc_dec(box->value);
        free(box);
    }
}

#ifdef _WIN32
static UINT hp_old_out_cp, hp_old_in_cp;
static int hp_cp_saved;
static void hp_restore_console_cp(void) {
    if (!hp_cp_saved) return;
    SetConsoleOutputCP(hp_old_out_cp);
    SetConsoleCP(hp_old_in_cp);
}
#endif

void hp_init(void) {
    if (hp_inited) return;
    hp_inited = true;
#ifdef _WIN32
    /* A Windows console defaults to an OEM codepage (437/850), so UTF-8
     * strings print as mojibake. Switch a real console to UTF-8 and restore
     * it on exit; a pipe or a file already receives the raw bytes. */
    {
        HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode;
        if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) {
            if (!hp_cp_saved) {
                hp_old_out_cp = GetConsoleOutputCP();
                hp_old_in_cp = GetConsoleCP();
                hp_cp_saved = 1;
                atexit(hp_restore_console_cp);
            }
            SetConsoleOutputCP(CP_UTF8);
            SetConsoleCP(CP_UTF8);
        }
    }
#endif
    setvbuf(stdout, NULL, _IONBF, 0);
}

void hp_shutdown(void) {
    if (hp_cur_try) {
        /* uncaught */
    }
}
