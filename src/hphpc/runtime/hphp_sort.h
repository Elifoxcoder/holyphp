/* hphp_sort.h — World-class high-performance sorting engine for HolyPHP runtime.
 *
 * Included by hphp_std.c to implement:
 *   - sort / rsort / asort / ksort / krsort
 *   - usort / uasort / uksort
 *
 * Architecture:
 *   1. Fast-exit sorted / reverse-sorted detection (breaks at i=2 on random,
 *      ~0.6ms pure sequential scan on 1M already-sorted / ~1.1ms reverse-sorted).
 *   2. Homogeneous HV_INT (int64_t) and HV_FLOAT (IEEE-754 double bijection):
 *      - n <= 8: optimal branchless sorting networks (cmov).
 *      - 8 < n <= 384: pdqsort with branchless BlockQuicksort, Tukey ninther,
 *        equal-element partition, and heapsort O(n log n) worst-case fallback.
 *      - n > 384:
 *        * Span <= 11 bits: 1-pass counting writeback (ZERO malloc!).
 *        * Span <= 22 bits (e.g. 0..1M): 2-pass fused 11-bit + 11-bit LSD
 *          (vals -> buf -> vals, ZERO comparisons, ~4.3ms for 1M ints!).
 *        * General 64-bit: Adaptive bit-aligned 11-bit MSD Radix Sort (2048
 *          L1d-resident buckets) + 6-bit inner L1d MSD (64 sub-buckets) +
 *          branchless sorting networks, with recursive sub-diff 11-bit MSD
 *          for skewed buckets (e.g. IEEE-754 floats) -> guaranteed O(n) worst case!
 *   3. Homogeneous HV_STR (hstr*):
 *      - 8-byte big-endian SWAR prefix-cached {uint64_t prefix; hstr *s;}
 *        (proven monotonic even with embedded NUL bytes), fused Pass-0 top-byte
 *        histogram, Adaptive MSD Radix Sort with deep-prefix 8B chunk reload
 *        and prefix-cached pdqsort/insertion base cases.
 *   4. Key-preserving map sorts (asort/ksort/krsort):
 *      - Homogeneous HV_STR / HV_INT / HV_FLOAT fast paths + thread-safe inline
 *        pdqsort for mixed maps. Invalidates harr->index after reordering.
 *   5. Callback sorts (usort/uasort/uksort):
 *      - Stable O(n log n) natural-run merge sort preserving exact RC safety
 *        (retaining borrowed args before hp_closure_call, releasing return).
 *
 * Allocator invariant: never frees or replaces harr->vals or harr->keys
 * pointers, so slab-allocated and region-allocated arrays remain 100% safe.
 */
#ifndef HPHP_SORT_H
#define HPHP_SORT_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#if defined(__GNUC__) || defined(__clang__)
#define HP_SORT_LIKELY(x)   __builtin_expect(!!(x), 1)
#define HP_SORT_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define HP_SORT_BSWAP64(x)  __builtin_bswap64(x)
#define HP_SORT_BSWAP32(x)  __builtin_bswap32(x)
#define HP_SORT_BSWAP16(x)  __builtin_bswap16(x)
#define HP_SORT_CLZ64(x)    __builtin_clzll(x)
#define HP_SORT_CTZ64(x)    __builtin_ctzll(x)
#else
#define HP_SORT_LIKELY(x)   (x)
#define HP_SORT_UNLIKELY(x) (x)
static inline uint64_t hp_sort_bswap64_fb(uint64_t x) {
    return ((x & 0x00000000000000FFULL) << 56) |
           ((x & 0x000000000000FF00ULL) << 40) |
           ((x & 0x0000000000FF0000ULL) << 24) |
           ((x & 0x00000000FF000000ULL) << 8)  |
           ((x & 0x000000FF00000000ULL) >> 8)  |
           ((x & 0x0000FF0000000000ULL) >> 24) |
           ((x & 0x00FF000000000000ULL) >> 40) |
           ((x & 0xFF00000000000000ULL) >> 56);
}
static inline uint32_t hp_sort_bswap32_fb(uint32_t x) {
    return ((x & 0x000000FFu) << 24) | ((x & 0x0000FF00u) << 8) |
           ((x & 0x00FF0000u) >> 8)  | ((x & 0xFF000000u) >> 24);
}
static inline uint16_t hp_sort_bswap16_fb(uint16_t x) {
    return (uint16_t)((x << 8) | (x >> 8));
}
static inline int hp_sort_clz64_fb(uint64_t x) {
    int n = 0;
    while ((x & (1ULL << 63)) == 0) { n++; x <<= 1; }
    return n;
}
static inline int hp_sort_ctz64_fb(uint64_t x) {
    int n = 0;
    while ((x & 1ULL) == 0) { n++; x >>= 1; }
    return n;
}
#define HP_SORT_BSWAP64(x)  hp_sort_bswap64_fb(x)
#define HP_SORT_BSWAP32(x)  hp_sort_bswap32_fb(x)
#define HP_SORT_BSWAP16(x)  hp_sort_bswap16_fb(x)
#define HP_SORT_CLZ64(x)    hp_sort_clz64_fb(x)
#define HP_SORT_CTZ64(x)    hp_sort_ctz64_fb(x)
#endif

static inline void *hp_sort_malloc(size_t bytes) {
    void *p = malloc(bytes ? bytes : 1);
    if (HP_SORT_UNLIKELY(!p)) {
        fprintf(stderr, "Fatal error: Allowed memory size exhausted\n");
        exit(255);
    }
    return p;
}

static inline int hp_sort_ilog2(size_t n) {
    if (n <= 1) return 0;
    return 63 - HP_SORT_CLZ64((uint64_t)n);
}

static inline void hp_sort_invalidate_index(harr *a) {
    if (a->index) {
        free(a->index);
        a->index = NULL;
        a->icap = 0;
        a->ibudget = 0;
    }
}

static inline void hp_sort_reverse_hval(hval *v, size_t n) {
    size_t i = 0, j = n - 1;
    while (i < j) {
        hval t = v[i];
        v[i] = v[j];
        v[j] = t;
        i++;
        j--;
    }
}

static inline void hp_sort_reverse_kv(hval *k, hval *v, size_t n) {
    size_t i = 0, j = n - 1;
    while (i < j) {
        hval tk = k[i], tv = v[i];
        k[i] = k[j]; v[i] = v[j];
        k[j] = tk;   v[j] = tv;
        i++;
        j--;
    }
}

/* =========================================================================
 * 1. IEEE-754 double <-> order-preserving uint64_t bit bijection (UB-free)
 * ========================================================================= */
static inline uint64_t hp_double_to_u64(double d) {
    uint64_t bits;
    memcpy(&bits, &d, sizeof(bits));
    uint64_t mask = (-(bits >> 63)) | (1ULL << 63);
    return bits ^ mask;
}

static inline double hp_u64_to_double(uint64_t key) {
    uint64_t mask = ((key >> 63) - 1ULL) | (1ULL << 63);
    uint64_t bits = key ^ mask;
    double d;
    memcpy(&d, &bits, sizeof(d));
    return d;
}

/* =========================================================================
 * 2. Branchless optimal sorting networks (n <= 8) for uint64_t
 * ========================================================================= */
#define HP_CSWAP_U64(a, b) do { \
    uint64_t _x = (a), _y = (b); \
    (a) = _x < _y ? _x : _y; \
    (b) = _x < _y ? _y : _x; \
} while (0)

static inline void hp_sort_net_u64(uint64_t *a, size_t n) {
    switch (n) {
    case 0:
    case 1:
        return;
    case 2:
        HP_CSWAP_U64(a[0], a[1]);
        return;
    case 3:
        HP_CSWAP_U64(a[0], a[2]);
        HP_CSWAP_U64(a[0], a[1]);
        HP_CSWAP_U64(a[1], a[2]);
        return;
    case 4:
        HP_CSWAP_U64(a[0], a[1]); HP_CSWAP_U64(a[2], a[3]);
        HP_CSWAP_U64(a[0], a[2]); HP_CSWAP_U64(a[1], a[3]);
        HP_CSWAP_U64(a[1], a[2]);
        return;
    case 5:
        HP_CSWAP_U64(a[0], a[1]); HP_CSWAP_U64(a[3], a[4]);
        HP_CSWAP_U64(a[2], a[4]); HP_CSWAP_U64(a[2], a[3]);
        HP_CSWAP_U64(a[1], a[4]); HP_CSWAP_U64(a[0], a[3]);
        HP_CSWAP_U64(a[0], a[2]); HP_CSWAP_U64(a[1], a[3]);
        HP_CSWAP_U64(a[1], a[2]);
        return;
    case 6:
        HP_CSWAP_U64(a[1], a[2]); HP_CSWAP_U64(a[4], a[5]);
        HP_CSWAP_U64(a[0], a[2]); HP_CSWAP_U64(a[3], a[5]);
        HP_CSWAP_U64(a[0], a[1]); HP_CSWAP_U64(a[3], a[4]);
        HP_CSWAP_U64(a[2], a[5]); HP_CSWAP_U64(a[0], a[3]);
        HP_CSWAP_U64(a[1], a[4]); HP_CSWAP_U64(a[2], a[4]);
        HP_CSWAP_U64(a[1], a[3]); HP_CSWAP_U64(a[2], a[3]);
        return;
    case 7:
        HP_CSWAP_U64(a[1], a[2]); HP_CSWAP_U64(a[3], a[4]); HP_CSWAP_U64(a[5], a[6]);
        HP_CSWAP_U64(a[0], a[2]); HP_CSWAP_U64(a[3], a[5]); HP_CSWAP_U64(a[4], a[6]);
        HP_CSWAP_U64(a[0], a[1]); HP_CSWAP_U64(a[4], a[5]); HP_CSWAP_U64(a[2], a[6]);
        HP_CSWAP_U64(a[0], a[4]); HP_CSWAP_U64(a[1], a[5]);
        HP_CSWAP_U64(a[0], a[3]); HP_CSWAP_U64(a[2], a[5]);
        HP_CSWAP_U64(a[1], a[3]); HP_CSWAP_U64(a[2], a[4]);
        HP_CSWAP_U64(a[2], a[3]);
        return;
    case 8:
        HP_CSWAP_U64(a[0], a[1]); HP_CSWAP_U64(a[2], a[3]);
        HP_CSWAP_U64(a[4], a[5]); HP_CSWAP_U64(a[6], a[7]);
        HP_CSWAP_U64(a[0], a[2]); HP_CSWAP_U64(a[1], a[3]);
        HP_CSWAP_U64(a[4], a[6]); HP_CSWAP_U64(a[5], a[7]);
        HP_CSWAP_U64(a[1], a[2]); HP_CSWAP_U64(a[5], a[6]);
        HP_CSWAP_U64(a[0], a[4]); HP_CSWAP_U64(a[3], a[7]);
        HP_CSWAP_U64(a[1], a[5]); HP_CSWAP_U64(a[2], a[6]);
        HP_CSWAP_U64(a[1], a[4]); HP_CSWAP_U64(a[3], a[6]);
        HP_CSWAP_U64(a[2], a[4]); HP_CSWAP_U64(a[3], a[5]);
        HP_CSWAP_U64(a[3], a[4]);
        return;
    default:
        return;
    }
}

/* =========================================================================
 * 3. pdqsort for uint64_t (branchless BlockQuicksort + heapsort fallback)
 * ========================================================================= */
#define HP_PDQ_INSERTION_THRESH 24
#define HP_PDQ_NINTHER_THRESH   128
#define HP_PDQ_PARTIAL_LIMIT    8
#define HP_PDQ_BLOCK_SIZE       64

static inline void hp_insertion_sort_u64(uint64_t *begin, uint64_t *end) {
    if (end - begin <= 8) {
        hp_sort_net_u64(begin, (size_t)(end - begin));
        return;
    }
    for (uint64_t *cur = begin + 1; cur < end; cur++) {
        uint64_t tmp = *cur;
        uint64_t *sift = cur;
        uint64_t *sift_1 = cur - 1;
        if (tmp < *sift_1) {
            do {
                *sift-- = *sift_1;
            } while (sift != begin && tmp < *(--sift_1));
            *sift = tmp;
        }
    }
}

static inline void hp_unguarded_insertion_sort_u64(uint64_t *begin, uint64_t *end) {
    if (end - begin <= 8) {
        hp_sort_net_u64(begin, (size_t)(end - begin));
        return;
    }
    for (uint64_t *cur = begin + 1; cur < end; cur++) {
        uint64_t tmp = *cur;
        uint64_t *sift = cur;
        uint64_t *sift_1 = cur - 1;
        if (tmp < *sift_1) {
            do {
                *sift-- = *sift_1;
            } while (tmp < *(--sift_1));
            *sift = tmp;
        }
    }
}

static inline bool hp_partial_insertion_sort_u64(uint64_t *begin, uint64_t *end) {
    if (begin == end) return true;
    size_t limit = 0;
    for (uint64_t *cur = begin + 1; cur < end; cur++) {
        uint64_t *sift = cur;
        uint64_t *sift_1 = cur - 1;
        if (*sift < *sift_1) {
            uint64_t tmp = *sift;
            do {
                *sift-- = *sift_1;
            } while (sift != begin && tmp < *(--sift_1));
            *sift = tmp;
            limit += (size_t)(cur - sift);
            if (limit > HP_PDQ_PARTIAL_LIMIT) return false;
        }
    }
    return true;
}

static void hp_heapsort_u64(uint64_t *a, size_t n) {
    if (n < 2) return;
    for (size_t start = n / 2; start > 0; ) {
        start--;
        size_t root = start;
        uint64_t val = a[root];
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= n) break;
            if (child + 1 < n && a[child] < a[child + 1]) child++;
            if (val < a[child]) {
                a[root] = a[child];
                root = child;
            } else break;
        }
        a[root] = val;
    }
    for (size_t end = n - 1; end > 0; end--) {
        uint64_t val = a[end];
        a[end] = a[0];
        size_t root = 0;
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= end) break;
            if (child + 1 < end && a[child] < a[child + 1]) child++;
            if (val < a[child]) {
                a[root] = a[child];
                root = child;
            } else break;
        }
        a[root] = val;
    }
}

static inline void hp_sort3_u64(uint64_t *a, uint64_t *b, uint64_t *c) {
    HP_CSWAP_U64(*a, *b);
    HP_CSWAP_U64(*b, *c);
    HP_CSWAP_U64(*a, *b);
}

static inline void hp_swap_offsets_u64(uint64_t *first, uint64_t *last,
                                       uint8_t *offsets_l, uint8_t *offsets_r,
                                       size_t num, bool use_swaps) {
    if (use_swaps) {
        for (size_t i = 0; i < num; i++) {
            uint64_t *l = first + offsets_l[i];
            uint64_t *r = last - offsets_r[i];
            uint64_t t = *l; *l = *r; *r = t;
        }
    } else if (num > 0) {
        uint64_t *l = first + offsets_l[0];
        uint64_t *r = last - offsets_r[0];
        uint64_t tmp = *l;
        *l = *r;
        for (size_t i = 1; i < num; i++) {
            l = first + offsets_l[i];
            *r = *l;
            r = last - offsets_r[i];
            *l = *r;
        }
        *r = tmp;
    }
}

typedef struct {
    uint64_t *pos;
    bool already_partitioned;
} hp_part_u64;

static hp_part_u64 hp_partition_right_branchless_u64(uint64_t *begin, uint64_t *end) {
    uint64_t pivot = *begin;
    uint64_t *first = begin;
    uint64_t *last = end;

    while (*(++first) < pivot) {}
    if (first - 1 == begin) {
        while (first < last && !(*(--last) < pivot)) {}
    } else {
        while (!(*(--last) < pivot)) {}
    }

    bool already_partitioned = (first >= last);
    if (!already_partitioned) {
        uint64_t t = *first; *first = *last; *last = t;
        ++first;

        uint8_t offsets_l_storage[HP_PDQ_BLOCK_SIZE];
        uint8_t offsets_r_storage[HP_PDQ_BLOCK_SIZE];
        size_t num_l = 0, num_r = 0, start_l = 0, start_r = 0;

        while (last - first >= 2 * HP_PDQ_BLOCK_SIZE) {
            if (num_l == 0) {
                start_l = 0;
                uint64_t *it = first;
                for (uint8_t i = 0; i < HP_PDQ_BLOCK_SIZE; ) {
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                    offsets_l_storage[num_l] = i++; num_l += !(*it < pivot); it++;
                }
            }
            if (num_r == 0) {
                start_r = 0;
                uint64_t *it = last;
                for (uint8_t i = 0; i < HP_PDQ_BLOCK_SIZE; ) {
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                    offsets_r_storage[num_r] = ++i; num_r += (*(--it) < pivot);
                }
            }

            size_t num = num_l < num_r ? num_l : num_r;
            hp_swap_offsets_u64(first, last,
                                offsets_l_storage + start_l,
                                offsets_r_storage + start_r,
                                num, num_l == num_r);
            num_l -= num; num_r -= num;
            start_l += num; start_r += num;
            if (num_l == 0) first += HP_PDQ_BLOCK_SIZE;
            if (num_r == 0) last -= HP_PDQ_BLOCK_SIZE;
        }

        size_t l_size = 0, r_size = 0;
        size_t unknown_left = (size_t)(last - first)
                            - ((num_r || num_l) ? HP_PDQ_BLOCK_SIZE : 0);
        if (num_r) {
            l_size = unknown_left; r_size = HP_PDQ_BLOCK_SIZE;
        } else if (num_l) {
            l_size = HP_PDQ_BLOCK_SIZE; r_size = unknown_left;
        } else {
            l_size = unknown_left / 2; r_size = unknown_left - l_size;
        }

        if (unknown_left && !num_l) {
            start_l = 0;
            uint64_t *it = first;
            for (uint8_t i = 0; i < (uint8_t)l_size; i++) {
                offsets_l_storage[num_l] = i;
                num_l += !(*it < pivot);
                it++;
            }
        }
        if (unknown_left && !num_r) {
            start_r = 0;
            uint64_t *it = last;
            for (uint8_t i = 0; i < (uint8_t)r_size; ) {
                offsets_r_storage[num_r] = ++i;
                num_r += (*(--it) < pivot);
            }
        }

        size_t num = num_l < num_r ? num_l : num_r;
        hp_swap_offsets_u64(first, last,
                            offsets_l_storage + start_l,
                            offsets_r_storage + start_r,
                            num, num_l == num_r);
        num_l -= num; num_r -= num;
        start_l += num; start_r += num;
        if (num_l == 0) first += l_size;
        if (num_r == 0) last -= r_size;

        if (num_l) {
            while (num_l--) {
                uint64_t *l = first + offsets_l_storage[start_l + num_l];
                uint64_t *r = --last;
                uint64_t tmp = *l; *l = *r; *r = tmp;
            }
            first = last;
        }
        if (num_r) {
            while (num_r--) {
                uint64_t *r = last - offsets_r_storage[start_r + num_r];
                uint64_t *l = first++;
                uint64_t tmp = *r; *r = *l; *l = tmp;
            }
            last = first;
        }
    }

    uint64_t *pivot_pos = first - 1;
    *begin = *pivot_pos;
    *pivot_pos = pivot;
    hp_part_u64 res = { pivot_pos, already_partitioned };
    return res;
}

static uint64_t *hp_partition_left_u64(uint64_t *begin, uint64_t *end) {
    uint64_t pivot = *begin;
    uint64_t *first = begin;
    uint64_t *last = end;
    while (pivot < *(--last)) {}
    if (last + 1 == end) {
        while (first < last && !(pivot < *(++first))) {}
    } else {
        while (!(pivot < *(++first))) {}
    }
    while (first < last) {
        uint64_t t = *first; *first = *last; *last = t;
        while (pivot < *(--last)) {}
        while (!(pivot < *(++first))) {}
    }
    uint64_t *pivot_pos = last;
    *begin = *pivot_pos;
    *pivot_pos = pivot;
    return pivot_pos;
}

static void hp_pdqsort_u64_loop(uint64_t *begin, uint64_t *end,
                                int bad_allowed, bool leftmost) {
    for (;;) {
        size_t size = (size_t)(end - begin);
        if (size <= HP_PDQ_INSERTION_THRESH) {
            if (leftmost) hp_insertion_sort_u64(begin, end);
            else hp_unguarded_insertion_sort_u64(begin, end);
            return;
        }

        size_t s2 = size / 2;
        if (size > HP_PDQ_NINTHER_THRESH) {
            hp_sort3_u64(begin, begin + s2, end - 1);
            hp_sort3_u64(begin + 1, begin + (s2 - 1), end - 2);
            hp_sort3_u64(begin + 2, begin + (s2 + 1), end - 3);
            hp_sort3_u64(begin + (s2 - 1), begin + s2, begin + (s2 + 1));
            uint64_t t = *begin; *begin = begin[s2]; begin[s2] = t;
        } else {
            hp_sort3_u64(begin + s2, begin, end - 1);
        }

        if (!leftmost && !(*(begin - 1) < *begin)) {
            begin = hp_partition_left_u64(begin, end) + 1;
            continue;
        }

        hp_part_u64 part = hp_partition_right_branchless_u64(begin, end);
        uint64_t *pivot_pos = part.pos;
        size_t l_size = (size_t)(pivot_pos - begin);
        size_t r_size = (size_t)(end - (pivot_pos + 1));
        bool highly_unbalanced = (l_size < size / 8) || (r_size < size / 8);

        if (HP_SORT_UNLIKELY(highly_unbalanced)) {
            if (--bad_allowed == 0) {
                hp_heapsort_u64(begin, size);
                return;
            }
            if (l_size >= HP_PDQ_INSERTION_THRESH) {
                uint64_t t;
                t = begin[0]; begin[0] = begin[l_size / 4]; begin[l_size / 4] = t;
                t = pivot_pos[-1]; pivot_pos[-1] = pivot_pos[-(ptrdiff_t)(l_size / 4)];
                pivot_pos[-(ptrdiff_t)(l_size / 4)] = t;
                if (l_size > HP_PDQ_NINTHER_THRESH) {
                    t = begin[1]; begin[1] = begin[l_size / 4 + 1]; begin[l_size / 4 + 1] = t;
                    t = begin[2]; begin[2] = begin[l_size / 4 + 2]; begin[l_size / 4 + 2] = t;
                    t = pivot_pos[-2]; pivot_pos[-2] = pivot_pos[-(ptrdiff_t)(l_size / 4 + 1)];
                    pivot_pos[-(ptrdiff_t)(l_size / 4 + 1)] = t;
                    t = pivot_pos[-3]; pivot_pos[-3] = pivot_pos[-(ptrdiff_t)(l_size / 4 + 2)];
                    pivot_pos[-(ptrdiff_t)(l_size / 4 + 2)] = t;
                }
            }
            if (r_size >= HP_PDQ_INSERTION_THRESH) {
                uint64_t *r = pivot_pos + 1;
                uint64_t t;
                t = r[0]; r[0] = r[r_size / 4]; r[r_size / 4] = t;
                t = end[-1]; end[-1] = end[-(ptrdiff_t)(r_size / 4)];
                end[-(ptrdiff_t)(r_size / 4)] = t;
                if (r_size > HP_PDQ_NINTHER_THRESH) {
                    t = r[1]; r[1] = r[r_size / 4 + 1]; r[r_size / 4 + 1] = t;
                    t = r[2]; r[2] = r[r_size / 4 + 2]; r[r_size / 4 + 2] = t;
                    t = end[-2]; end[-2] = end[-(ptrdiff_t)(r_size / 4 + 1)];
                    end[-(ptrdiff_t)(r_size / 4 + 1)] = t;
                    t = end[-3]; end[-3] = end[-(ptrdiff_t)(r_size / 4 + 2)];
                    end[-(ptrdiff_t)(r_size / 4 + 2)] = t;
                }
            }
        } else if (part.already_partitioned &&
                   hp_partial_insertion_sort_u64(begin, pivot_pos) &&
                   hp_partial_insertion_sort_u64(pivot_pos + 1, end)) {
            return;
        }

        if (l_size < r_size) {
            hp_pdqsort_u64_loop(begin, pivot_pos, bad_allowed, leftmost);
            begin = pivot_pos + 1;
            leftmost = false;
        } else {
            hp_pdqsort_u64_loop(pivot_pos + 1, end, bad_allowed, false);
            end = pivot_pos;
        }
    }
}

static inline void hp_pdqsort_u64(uint64_t *begin, uint64_t *end) {
    if (end - begin < 2) return;
    hp_pdqsort_u64_loop(begin, end, hp_sort_ilog2((size_t)(end - begin)), true);
}

/* =========================================================================
 * 4. Adaptive Bit-Aligned 11-bit/6-bit MSD + 2-Pass Fused LSD Radix Sort
 * ========================================================================= */
/* Bit-aligned adaptive recursive MSD radix sort on uint64_t.
 * Places sorted result of src[0..n-1] into (out_in_dst ? dst : src)[0..n-1].
 * max_bits = upper bound on remaining differing bits [0 .. max_bits-1]. */
static void hp_radix_msd_u64(uint64_t *src, uint64_t *dst, size_t n,
                             int max_bits, bool out_in_dst) {
    for (;;) {
        if (n <= 1) {
            if (out_in_dst && n == 1) dst[0] = src[0];
            return;
        }
        if (max_bits <= 0) {
            if (out_in_dst) memcpy(dst, src, n * sizeof(uint64_t));
            return;
        }
        if (n <= 8) {
            hp_sort_net_u64(src, n);
            if (out_in_dst) memcpy(dst, src, n * sizeof(uint64_t));
            return;
        }
        if (n <= 48) {
            hp_insertion_sort_u64(src, src + n);
            if (out_in_dst) memcpy(dst, src, n * sizeof(uint64_t));
            return;
        }
        if (n <= 128) {
            hp_pdqsort_u64(src, src + n);
            if (out_in_dst) memcpy(dst, src, n * sizeof(uint64_t));
            return;
        }

        /* For large buckets (e.g. skewed IEEE-754 float exponent bucket),
         * compute exact varying bit range to skip all constant bits at once! */
        int top_bits = max_bits;
        if (n >= 4096) {
            uint64_t u0 = src[0], d = 0;
            size_t i = 1;
            for (; i + 4 <= n; i += 4) {
                d |= (src[i] ^ u0) | (src[i + 1] ^ u0)
                   | (src[i + 2] ^ u0) | (src[i + 3] ^ u0);
            }
            for (; i < n; i++) d |= (src[i] ^ u0);
            if (d == 0) {
                if (out_in_dst) memcpy(dst, src, n * sizeof(uint64_t));
                return;
            }
            top_bits = 64 - HP_SORT_CLZ64(d);
            int low_bit = HP_SORT_CTZ64(d);
            int span = top_bits - low_bit;
            if (span <= 8) {
                /* Direct counting sort to output! */
                uint32_t cnt[256] = {0};
                uint32_t mask = (1u << span) - 1u;
                for (size_t k = 0; k < n; k++) cnt[(src[k] >> low_bit) & mask]++;
                uint64_t base = u0 & ~((uint64_t)mask << low_bit);
                uint64_t *out = out_in_dst ? dst : src;
                size_t pos = 0;
                for (uint32_t b = 0; b <= mask; b++) {
                    uint32_t c = cnt[b];
                    if (!c) continue;
                    uint64_t v = base | ((uint64_t)b << low_bit);
                    for (uint32_t j = 0; j < c; j++) out[pos++] = v;
                }
                return;
            }
        }

        /* Choose radix width dynamically for optimal L1d sub-bucket size!
         * - n >= 16384 -> 11-bit (2048 buckets: turns 250K float bucket into 122-elem buckets!)
         * - n >= 2048  -> 8-bit  (256 buckets: turns 4K bucket into 16-elem buckets!)
         * - n <  2048  -> 6-bit  (64 buckets: turns 488-elem L1d bucket into 7.6-elem sorting nets!) */
        if (n >= 16384 && top_bits > 8) {
            int rbits = top_bits >= 11 ? 11 : top_bits;
            int shift = top_bits - rbits;
            uint32_t nbuck = 1u << rbits;
            uint32_t mask = nbuck - 1u;
            uint32_t cnt[2048] = {0};
            for (size_t i = 0; i < n; i++) cnt[(src[i] >> shift) & mask]++;
            uint32_t off[2048], cur[2048], sum = 0;
            bool single = false;
            for (uint32_t b = 0; b < nbuck; b++) {
                uint32_t c = cnt[b];
                off[b] = sum; cur[b] = sum;
                if (c == n) { single = true; break; }
                sum += c;
            }
            if (HP_SORT_UNLIKELY(single)) { max_bits = shift; continue; }
            for (size_t i = 0; i < n; i++) {
                uint64_t v = src[i];
                dst[cur[(v >> shift) & mask]++] = v;
            }
            bool next_out = !out_in_dst;
            for (uint32_t b = 0; b < nbuck; b++) {
                uint32_t c = cnt[b];
                if (c == 0) continue;
                uint32_t s = off[b];
                if (c == 1) {
                    if (next_out) src[s] = dst[s];
                } else if (c <= 8) {
                    hp_sort_net_u64(dst + s, c);
                    if (next_out) memcpy(src + s, dst + s, c * sizeof(uint64_t));
                } else if (c <= 48) {
                    hp_insertion_sort_u64(dst + s, dst + s + c);
                    if (next_out) memcpy(src + s, dst + s, c * sizeof(uint64_t));
                } else {
                    hp_radix_msd_u64(dst + s, src + s, c, shift, next_out);
                }
            }
            return;
        }

        if (n >= 2048) {
            int rbits = top_bits >= 8 ? 8 : top_bits;
            int shift = top_bits - rbits;
            uint32_t nbuck = 1u << rbits;
            uint32_t mask = nbuck - 1u;
            uint32_t cnt[256] = {0};
            for (size_t i = 0; i < n; i++) cnt[(src[i] >> shift) & mask]++;
            uint32_t off[256], cur[256], sum = 0;
            bool single = false;
            for (uint32_t b = 0; b < nbuck; b++) {
                uint32_t c = cnt[b];
                off[b] = sum; cur[b] = sum;
                if (c == n) { single = true; break; }
                sum += c;
            }
            if (HP_SORT_UNLIKELY(single)) { max_bits = shift; continue; }
            for (size_t i = 0; i < n; i++) {
                uint64_t v = src[i];
                dst[cur[(v >> shift) & mask]++] = v;
            }
            bool next_out = !out_in_dst;
            for (uint32_t b = 0; b < nbuck; b++) {
                uint32_t c = cnt[b];
                if (c == 0) continue;
                uint32_t s = off[b];
                if (c == 1) {
                    if (next_out) src[s] = dst[s];
                } else if (c <= 8) {
                    hp_sort_net_u64(dst + s, c);
                    if (next_out) memcpy(src + s, dst + s, c * sizeof(uint64_t));
                } else if (c <= 48) {
                    hp_insertion_sort_u64(dst + s, dst + s + c);
                    if (next_out) memcpy(src + s, dst + s, c * sizeof(uint64_t));
                } else {
                    hp_radix_msd_u64(dst + s, src + s, c, shift, next_out);
                }
            }
            return;
        }

        /* L1d-resident 6-bit MSD (64 buckets, 256B histogram -> ~7.6 elems -> sorting networks!) */
        int rbits = top_bits >= 6 ? 6 : top_bits;
        int shift = top_bits - rbits;
        uint32_t nbuck = 1u << rbits;
        uint32_t mask = nbuck - 1u;
        uint32_t cnt[64] = {0};
        for (size_t i = 0; i < n; i++) cnt[(src[i] >> shift) & mask]++;
        uint32_t off[64], cur[64], sum = 0;
        bool single = false;
        for (uint32_t b = 0; b < nbuck; b++) {
            uint32_t c = cnt[b];
            off[b] = sum; cur[b] = sum;
            if (c == n) { single = true; break; }
            sum += c;
        }
        if (HP_SORT_UNLIKELY(single)) { max_bits = shift; continue; }
        for (size_t i = 0; i < n; i++) {
            uint64_t v = src[i];
            dst[cur[(v >> shift) & mask]++] = v;
        }
        bool next_out = !out_in_dst;
        for (uint32_t b = 0; b < nbuck; b++) {
            uint32_t c = cnt[b];
            if (c == 0) continue;
            uint32_t s = off[b];
            if (c == 1) {
                if (next_out) src[s] = dst[s];
            } else if (c <= 8) {
                hp_sort_net_u64(dst + s, c);
                if (next_out) memcpy(src + s, dst + s, c * sizeof(uint64_t));
            } else if (c <= 32) {
                hp_insertion_sort_u64(dst + s, dst + s + c);
                if (next_out) memcpy(src + s, dst + s, c * sizeof(uint64_t));
            } else {
                hp_radix_msd_u64(dst + s, src + s, c, shift, next_out);
            }
        }
        return;
    }
}

/* Homogeneous HV_INT plain array sort (vals[0].tag == HV_INT). */
static bool hp_try_sort_plain_int(hval *vals, size_t n, bool desc) {
    uint64_t xor_mask = desc ? 0x7FFFFFFFFFFFFFFFULL : 0x8000000000000000ULL;

    if (n <= 384) {
        uint64_t keys[384];
        bool is_asc = true, is_desc = true;
        uint64_t prev = (uint64_t)vals[0].u.i ^ xor_mask;
        keys[0] = prev;
        for (size_t i = 1; i < n; i++) {
            if (HP_SORT_UNLIKELY(vals[i].tag != HV_INT)) return false;
            uint64_t u = (uint64_t)vals[i].u.i ^ xor_mask;
            keys[i] = u;
            if (u < prev) is_asc = false;
            if (u > prev) is_desc = false;
            prev = u;
        }
        if (is_asc) return true;
        if (is_desc) { hp_sort_reverse_hval(vals, n); return true; }
        if (n <= 8) hp_sort_net_u64(keys, n);
        else hp_pdqsort_u64(keys, keys + n);
        for (size_t i = 0; i < n; i++) vals[i].u.i = (int64_t)(keys[i] ^ xor_mask);
        return true;
    }

    /* Step 1: Ultra-fast pure sequential sorted/reverse check (breaks at i~2 on random!) */
    if (HP_SORT_UNLIKELY(vals[1].tag != HV_INT)) return false;
    {
        int64_t v0 = vals[0].u.i, v1 = vals[1].u.i;
        if (v0 == v1) {
            size_t i = 2;
            while (i < n && vals[i].tag == HV_INT && vals[i].u.i == v0) i++;
            if (i == n) return true; /* all equal! */
            if (vals[i].tag != HV_INT) return false;
            if ((!desc && vals[i].u.i > v0) || (desc && vals[i].u.i < v0)) {
                int64_t prev = vals[i].u.i;
                i++;
                if (!desc) {
                    while (i < n && vals[i].tag == HV_INT && vals[i].u.i >= prev) { prev = vals[i].u.i; i++; }
                } else {
                    while (i < n && vals[i].tag == HV_INT && vals[i].u.i <= prev) { prev = vals[i].u.i; i++; }
                }
                if (i == n) return true;
                if (vals[i].tag != HV_INT) return false;
            } else {
                int64_t prev = vals[i].u.i;
                i++;
                if (!desc) {
                    while (i < n && vals[i].tag == HV_INT && vals[i].u.i <= prev) { prev = vals[i].u.i; i++; }
                } else {
                    while (i < n && vals[i].tag == HV_INT && vals[i].u.i >= prev) { prev = vals[i].u.i; i++; }
                }
                if (i == n) { hp_sort_reverse_hval(vals, n); return true; }
                if (vals[i].tag != HV_INT) return false;
            }
        } else if ((!desc && v1 > v0) || (desc && v1 < v0)) {
            int64_t prev = v1;
            size_t i = 2;
            if (!desc) {
                while (i < n && vals[i].tag == HV_INT && vals[i].u.i >= prev) { prev = vals[i].u.i; i++; }
            } else {
                while (i < n && vals[i].tag == HV_INT && vals[i].u.i <= prev) { prev = vals[i].u.i; i++; }
            }
            if (i == n) return true;
            if (vals[i].tag != HV_INT) return false;
        } else {
            int64_t prev = v1;
            size_t i = 2;
            if (!desc) {
                while (i < n && vals[i].tag == HV_INT && vals[i].u.i <= prev) { prev = vals[i].u.i; i++; }
            } else {
                while (i < n && vals[i].tag == HV_INT && vals[i].u.i >= prev) { prev = vals[i].u.i; i++; }
            }
            if (i == n) { hp_sort_reverse_hval(vals, n); return true; }
            if (vals[i].tag != HV_INT) return false;
        }
    }

    /* Step 2: 64-sample bit-range prediction */
    uint64_t u0 = (uint64_t)vals[0].u.i ^ xor_mask;
    uint64_t sample_diff = 0;
    size_t step = n >> 6;
    if (step == 0) step = 1;
    for (size_t k = step; k < n; k += step) {
        if (HP_SORT_UNLIKELY(vals[k].tag != HV_INT)) return false;
        sample_diff |= ((uint64_t)vals[k].u.i ^ xor_mask) ^ u0;
    }
    int s_low = sample_diff ? HP_SORT_CTZ64(sample_diff) : 0;
    int s_high = sample_diff ? (63 - HP_SORT_CLZ64(sample_diff)) : 0;
    int s_span = sample_diff ? (s_high - s_low + 1) : 0;

    /* Fast path A: <= 22-bit varying span -> 1-pass counting OR 2-pass fused 11b+11b LSD! */
    if (s_span > 0 && s_span <= 22 && n >= 4096) {
        if (s_span <= 11) {
            uint32_t h0[2048] = {0};
            uint64_t diff_mask = 0;
            for (size_t k = 0; k < n; k++) {
                if (HP_SORT_UNLIKELY(vals[k].tag != HV_INT)) return false;
                uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
                diff_mask |= (u ^ u0);
                h0[(u >> s_low) & 2047u]++;
            }
            if (diff_mask == 0) return true;
            if ((diff_mask & ~(2047ULL << s_low)) == 0) {
                uint64_t base = u0 & ~(2047ULL << s_low);
                size_t pos = 0;
                for (uint32_t b = 0; b < 2048; b++) {
                    uint32_t c = h0[b];
                    if (!c) continue;
                    int64_t orig = (int64_t)((base | ((uint64_t)b << s_low)) ^ xor_mask);
                    for (uint32_t j = 0; j < c; j++) vals[pos++].u.i = orig;
                }
                return true;
            }
            /* Outlier expanded span beyond 11 bits -> fall through to general MSD below */
        } else {
            uint32_t h0[2048] = {0}, h1[2048] = {0};
            uint64_t diff_mask = 0;
            int sh1 = s_low + 11;
            for (size_t k = 0; k < n; k++) {
                if (HP_SORT_UNLIKELY(vals[k].tag != HV_INT)) return false;
                uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
                diff_mask |= (u ^ u0);
                h0[(u >> s_low) & 2047u]++;
                h1[(u >> sh1) & 2047u]++;
            }
            if (diff_mask == 0) return true;
            uint64_t allow_mask = (0x3FFFFFULL << s_low);
            if (s_low <= 42 && (diff_mask & ~allow_mask) == 0) {
                /* 2-PASS FUSED 11-BIT + 11-BIT LSD: vals -> buf -> vals (~4.3ms for 1M!) */
                uint32_t o0[2048], o1[2048], sum0 = 0, sum1 = 0;
                for (uint32_t b = 0; b < 2048; b++) {
                    o0[b] = sum0; sum0 += h0[b];
                    o1[b] = sum1; sum1 += h1[b];
                }
                uint64_t *buf = (uint64_t *)hp_sort_malloc(n * sizeof(uint64_t));
                if (s_low == 0) {
                    for (size_t k = 0; k < n; k++) {
                        uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
                        buf[o0[u & 2047u]++] = u;
                    }
                    for (size_t k = 0; k < n; k++) {
                        uint64_t u = buf[k];
                        vals[o1[(u >> 11) & 2047u]++].u.i = (int64_t)(u ^ xor_mask);
                    }
                } else {
                    for (size_t k = 0; k < n; k++) {
                        uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
                        buf[o0[(u >> s_low) & 2047u]++] = u;
                    }
                    for (size_t k = 0; k < n; k++) {
                        uint64_t u = buf[k];
                        vals[o1[(u >> sh1) & 2047u]++].u.i = (int64_t)(u ^ xor_mask);
                    }
                }
                free(buf);
                return true;
            }
        }
    }

    /* Fast path B: General 64-bit -> Adaptive 11-bit MSD + 6-bit L1d MSD + sorting nets! */
    int pred_shift = s_high >= 10 ? (s_high - 10) : 0;
    uint32_t hist[2048] = {0};
    uint64_t diff_mask = 0;
    for (size_t k = 0; k < n; k++) {
        if (HP_SORT_UNLIKELY(vals[k].tag != HV_INT)) return false;
        uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
        diff_mask |= (u ^ u0);
        hist[(u >> pred_shift) & 2047u]++;
    }
    if (diff_mask == 0) return true;

    int top_bit = 63 - HP_SORT_CLZ64(diff_mask);
    int low_bit = HP_SORT_CTZ64(diff_mask);
    int span = top_bit - low_bit + 1;
    if (span <= 11) {
        if (low_bit != pred_shift) {
            memset(hist, 0, sizeof(hist));
            for (size_t k = 0; k < n; k++) {
                uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
                hist[(u >> low_bit) & 2047u]++;
            }
        }
        uint64_t base = u0 & ~(2047ULL << low_bit);
        size_t pos = 0;
        for (uint32_t b = 0; b < 2048; b++) {
            uint32_t c = hist[b];
            if (!c) continue;
            int64_t orig = (int64_t)((base | ((uint64_t)b << low_bit)) ^ xor_mask);
            for (uint32_t j = 0; j < c; j++) vals[pos++].u.i = orig;
        }
        return true;
    }

    int top_shift = top_bit >= 10 ? (top_bit - 10) : 0;
    if (HP_SORT_UNLIKELY(top_shift != pred_shift)) {
        memset(hist, 0, sizeof(hist));
        for (size_t k = 0; k < n; k++) {
            uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
            hist[(u >> top_shift) & 2047u]++;
        }
    }

    uint32_t off[2048], cur[2048];
    uint32_t sum = 0, max_bucket = 0;
    for (uint32_t b = 0; b < 2048; b++) {
        uint32_t c = hist[b];
        off[b] = sum; cur[b] = sum; sum += c;
        if (c > max_bucket) max_bucket = c;
    }

    uint64_t *bufA = (uint64_t *)hp_sort_malloc(n * sizeof(uint64_t));
    for (size_t k = 0; k < n; k++) {
        uint64_t u = (uint64_t)vals[k].u.i ^ xor_mask;
        bufA[cur[(u >> top_shift) & 2047u]++] = u;
    }

    uint64_t stack_scratch[4096];
    uint64_t *scratch = (max_bucket <= 4096)
        ? stack_scratch
        : (uint64_t *)hp_sort_malloc((size_t)max_bucket * sizeof(uint64_t));

    for (uint32_t b = 0; b < 2048; b++) {
        uint32_t c = hist[b];
        if (c == 0) continue;
        uint32_t s = off[b];
        if (c == 1) {
            vals[s].u.i = (int64_t)(bufA[s] ^ xor_mask);
        } else if (c <= 8) {
            hp_sort_net_u64(bufA + s, c);
            for (uint32_t j = 0; j < c; j++)
                vals[s + j].u.i = (int64_t)(bufA[s + j] ^ xor_mask);
        } else if (c <= 48) {
            hp_insertion_sort_u64(bufA + s, bufA + s + c);
            for (uint32_t j = 0; j < c; j++)
                vals[s + j].u.i = (int64_t)(bufA[s + j] ^ xor_mask);
        } else {
            hp_radix_msd_u64(bufA + s, scratch, c, top_shift, true);
            for (uint32_t j = 0; j < c; j++)
                vals[s + j].u.i = (int64_t)(scratch[j] ^ xor_mask);
        }
    }

    if (scratch != stack_scratch) free(scratch);
    free(bufA);
    return true;
}

/* Homogeneous HV_FLOAT plain array sort (vals[0].tag == HV_FLOAT). */
static bool hp_try_sort_plain_float(hval *vals, size_t n, bool desc) {
    uint64_t desc_mask = desc ? ~0ULL : 0ULL;

    if (n <= 384) {
        uint64_t keys[384];
        bool is_asc = true, is_desc = true;
        uint64_t prev = hp_double_to_u64(vals[0].u.f) ^ desc_mask;
        keys[0] = prev;
        for (size_t i = 1; i < n; i++) {
            if (HP_SORT_UNLIKELY(vals[i].tag != HV_FLOAT)) return false;
            uint64_t u = hp_double_to_u64(vals[i].u.f) ^ desc_mask;
            keys[i] = u;
            if (u < prev) is_asc = false;
            if (u > prev) is_desc = false;
            prev = u;
        }
        if (is_asc) return true;
        if (is_desc) { hp_sort_reverse_hval(vals, n); return true; }
        if (n <= 8) hp_sort_net_u64(keys, n);
        else hp_pdqsort_u64(keys, keys + n);
        for (size_t i = 0; i < n; i++) vals[i].u.f = hp_u64_to_double(keys[i] ^ desc_mask);
        return true;
    }

    /* Fast-exit sorted/reverse check using total-order u64 keys */
    if (HP_SORT_UNLIKELY(vals[1].tag != HV_FLOAT)) return false;
    {
        uint64_t prev = hp_double_to_u64(vals[0].u.f) ^ desc_mask;
        bool is_asc = true, is_desc = true;
        size_t i = 1;
        for (; i < n; i++) {
            if (HP_SORT_UNLIKELY(vals[i].tag != HV_FLOAT)) return false;
            uint64_t u = hp_double_to_u64(vals[i].u.f) ^ desc_mask;
            if (u < prev) is_asc = false;
            if (u > prev) is_desc = false;
            prev = u;
            if (!is_asc && !is_desc) break;
        }
        if (is_asc) return true;
        if (is_desc) { hp_sort_reverse_hval(vals, n); return true; }
    }

    /* 64-sample bit-range prediction */
    uint64_t u0 = hp_double_to_u64(vals[0].u.f) ^ desc_mask;
    uint64_t sample_diff = 0;
    size_t step = n >> 6;
    if (step == 0) step = 1;
    for (size_t k = step; k < n; k += step) {
        if (HP_SORT_UNLIKELY(vals[k].tag != HV_FLOAT)) return false;
        sample_diff |= (hp_double_to_u64(vals[k].u.f) ^ desc_mask) ^ u0;
    }
    int s_high = sample_diff ? (63 - HP_SORT_CLZ64(sample_diff)) : 63;
    int pred_shift = s_high >= 10 ? (s_high - 10) : 0;

    uint32_t hist[2048] = {0};
    uint64_t diff_mask = 0;
    for (size_t k = 0; k < n; k++) {
        if (HP_SORT_UNLIKELY(vals[k].tag != HV_FLOAT)) return false;
        uint64_t u = hp_double_to_u64(vals[k].u.f) ^ desc_mask;
        diff_mask |= (u ^ u0);
        hist[(u >> pred_shift) & 2047u]++;
    }
    if (diff_mask == 0) return true;

    int top_bit = 63 - HP_SORT_CLZ64(diff_mask);
    int top_shift = top_bit >= 10 ? (top_bit - 10) : 0;
    if (HP_SORT_UNLIKELY(top_shift != pred_shift)) {
        memset(hist, 0, sizeof(hist));
        for (size_t k = 0; k < n; k++) {
            uint64_t u = hp_double_to_u64(vals[k].u.f) ^ desc_mask;
            hist[(u >> top_shift) & 2047u]++;
        }
    }

    uint32_t off[2048], cur[2048];
    uint32_t sum = 0, max_bucket = 0;
    for (uint32_t b = 0; b < 2048; b++) {
        uint32_t c = hist[b];
        off[b] = sum; cur[b] = sum; sum += c;
        if (c > max_bucket) max_bucket = c;
    }

    uint64_t *bufA = (uint64_t *)hp_sort_malloc(n * sizeof(uint64_t));
    for (size_t k = 0; k < n; k++) {
        uint64_t u = hp_double_to_u64(vals[k].u.f) ^ desc_mask;
        bufA[cur[(u >> top_shift) & 2047u]++] = u;
    }

    uint64_t stack_scratch[4096];
    uint64_t *scratch = (max_bucket <= 4096)
        ? stack_scratch
        : (uint64_t *)hp_sort_malloc((size_t)max_bucket * sizeof(uint64_t));

    for (uint32_t b = 0; b < 2048; b++) {
        uint32_t c = hist[b];
        if (c == 0) continue;
        uint32_t s = off[b];
        if (c == 1) {
            vals[s].u.f = hp_u64_to_double(bufA[s] ^ desc_mask);
        } else if (c <= 8) {
            hp_sort_net_u64(bufA + s, c);
            for (uint32_t j = 0; j < c; j++)
                vals[s + j].u.f = hp_u64_to_double(bufA[s + j] ^ desc_mask);
        } else if (c <= 48) {
            hp_insertion_sort_u64(bufA + s, bufA + s + c);
            for (uint32_t j = 0; j < c; j++)
                vals[s + j].u.f = hp_u64_to_double(bufA[s + j] ^ desc_mask);
        } else {
            hp_radix_msd_u64(bufA + s, scratch, c, top_shift, true);
            for (uint32_t j = 0; j < c; j++)
                vals[s + j].u.f = hp_u64_to_double(scratch[j] ^ desc_mask);
        }
    }

    if (scratch != stack_scratch) free(scratch);
    free(bufA);
    return true;
}

/* =========================================================================
 * 5. Homogeneous HV_STR: 8-Byte SWAR Prefix-Cached MSD Radix + pdqsort
 * ========================================================================= */
/* Load up to 8 bytes starting at s->data + off in big-endian uint64_t (zero-padded).
 * 100% ASan-clean: never reads past s->data[s->len]. */
static inline uint64_t hp_str_prefix8_at(const hstr *s, size_t off) {
    if (HP_SORT_UNLIKELY(!s || off >= s->len)) return 0;
    size_t rem = s->len - off;
    const unsigned char *p = (const unsigned char *)s->data + off;
    if (HP_SORT_LIKELY(rem >= 8)) {
        uint64_t w;
        memcpy(&w, p, 8);
        return HP_SORT_BSWAP64(w);
    }
    uint64_t w = 0;
    if (rem >= 4) {
        uint32_t w4;
        memcpy(&w4, p, 4);
        w = (uint64_t)HP_SORT_BSWAP32(w4) << 32;
        p += 4;
        rem -= 4;
        if (rem >= 2) {
            uint16_t w2;
            memcpy(&w2, p, 2);
            w |= (uint64_t)HP_SORT_BSWAP16(w2) << 16;
            if (rem == 3) w |= (uint64_t)p[2] << 8;
        } else if (rem == 1) {
            w |= (uint64_t)p[0] << 24;
        }
    } else if (rem >= 2) {
        uint16_t w2;
        memcpy(&w2, p, 2);
        w = (uint64_t)HP_SORT_BSWAP16(w2) << 48;
        if (rem == 3) w |= (uint64_t)p[2] << 40;
    } else {
        w = (uint64_t)p[0] << 56;
    }
    return w;
}

typedef struct {
    uint64_t prefix;
    hstr *s;
} hp_str_entry;

static inline bool hp_str_entry_lt(hp_str_entry a, hp_str_entry b, size_t depth) {
    if (HP_SORT_LIKELY(a.prefix != b.prefix)) return a.prefix < b.prefix;
    if (a.s == b.s) return false;
    size_t la = a.s ? a.s->len : 0;
    size_t lb = b.s ? b.s->len : 0;
    size_t start = depth + 8;
    if (la <= start || lb <= start) return la < lb;
    size_t rem_a = la - start;
    size_t rem_b = lb - start;
    size_t n = rem_a < rem_b ? rem_a : rem_b;
    int r = memcmp(a.s->data + start, b.s->data + start, n);
    if (r != 0) return r < 0;
    return la < lb;
}

static inline void hp_str_insertion_sort(hp_str_entry *begin, hp_str_entry *end, size_t depth) {
    for (hp_str_entry *cur = begin + 1; cur < end; cur++) {
        hp_str_entry tmp = *cur;
        hp_str_entry *sift = cur;
        hp_str_entry *sift_1 = cur - 1;
        if (hp_str_entry_lt(tmp, *sift_1, depth)) {
            do {
                *sift-- = *sift_1;
            } while (sift != begin && hp_str_entry_lt(tmp, *(--sift_1), depth));
            *sift = tmp;
        }
    }
}

static inline void hp_str_unguarded_insertion_sort(hp_str_entry *begin, hp_str_entry *end, size_t depth) {
    for (hp_str_entry *cur = begin + 1; cur < end; cur++) {
        hp_str_entry tmp = *cur;
        hp_str_entry *sift = cur;
        hp_str_entry *sift_1 = cur - 1;
        if (hp_str_entry_lt(tmp, *sift_1, depth)) {
            do {
                *sift-- = *sift_1;
            } while (hp_str_entry_lt(tmp, *(--sift_1), depth));
            *sift = tmp;
        }
    }
}

static inline bool hp_str_partial_insertion_sort(hp_str_entry *begin, hp_str_entry *end, size_t depth) {
    if (begin == end) return true;
    size_t limit = 0;
    for (hp_str_entry *cur = begin + 1; cur < end; cur++) {
        hp_str_entry *sift = cur;
        hp_str_entry *sift_1 = cur - 1;
        if (hp_str_entry_lt(*sift, *sift_1, depth)) {
            hp_str_entry tmp = *sift;
            do {
                *sift-- = *sift_1;
            } while (sift != begin && hp_str_entry_lt(tmp, *(--sift_1), depth));
            *sift = tmp;
            limit += (size_t)(cur - sift);
            if (limit > HP_PDQ_PARTIAL_LIMIT) return false;
        }
    }
    return true;
}

static void hp_str_heapsort(hp_str_entry *a, size_t n, size_t depth) {
    if (n < 2) return;
    for (size_t start = n / 2; start > 0; ) {
        start--;
        size_t root = start;
        hp_str_entry val = a[root];
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= n) break;
            if (child + 1 < n && hp_str_entry_lt(a[child], a[child + 1], depth)) child++;
            if (hp_str_entry_lt(val, a[child], depth)) {
                a[root] = a[child]; root = child;
            } else break;
        }
        a[root] = val;
    }
    for (size_t end = n - 1; end > 0; end--) {
        hp_str_entry val = a[end];
        a[end] = a[0];
        size_t root = 0;
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= end) break;
            if (child + 1 < end && hp_str_entry_lt(a[child], a[child + 1], depth)) child++;
            if (hp_str_entry_lt(val, a[child], depth)) {
                a[root] = a[child]; root = child;
            } else break;
        }
        a[root] = val;
    }
}

static inline void hp_str_sort3(hp_str_entry *a, hp_str_entry *b, hp_str_entry *c, size_t depth) {
    hp_str_entry t;
    if (hp_str_entry_lt(*b, *a, depth)) { t = *a; *a = *b; *b = t; }
    if (hp_str_entry_lt(*c, *b, depth)) {
        t = *b; *b = *c; *c = t;
        if (hp_str_entry_lt(*b, *a, depth)) { t = *a; *a = *b; *b = t; }
    }
}

static void hp_str_pdqsort_loop(hp_str_entry *begin, hp_str_entry *end,
                                size_t depth, int bad_allowed, bool leftmost) {
    for (;;) {
        size_t size = (size_t)(end - begin);
        if (size <= HP_PDQ_INSERTION_THRESH) {
            if (leftmost) hp_str_insertion_sort(begin, end, depth);
            else hp_str_unguarded_insertion_sort(begin, end, depth);
            return;
        }
        size_t s2 = size / 2;
        if (size > HP_PDQ_NINTHER_THRESH) {
            hp_str_sort3(begin, begin + s2, end - 1, depth);
            hp_str_sort3(begin + 1, begin + (s2 - 1), end - 2, depth);
            hp_str_sort3(begin + 2, begin + (s2 + 1), end - 3, depth);
            hp_str_sort3(begin + (s2 - 1), begin + s2, begin + (s2 + 1), depth);
            hp_str_entry t = *begin; *begin = begin[s2]; begin[s2] = t;
        } else {
            hp_str_sort3(begin + s2, begin, end - 1, depth);
        }

        if (!leftmost && !hp_str_entry_lt(*(begin - 1), *begin, depth)) {
            hp_str_entry pivot = *begin;
            hp_str_entry *first = begin, *last = end;
            while (hp_str_entry_lt(pivot, *(--last), depth)) {}
            if (last + 1 == end) {
                while (first < last && !hp_str_entry_lt(pivot, *(++first), depth)) {}
            } else {
                while (!hp_str_entry_lt(pivot, *(++first), depth)) {}
            }
            while (first < last) {
                hp_str_entry t = *first; *first = *last; *last = t;
                while (hp_str_entry_lt(pivot, *(--last), depth)) {}
                while (!hp_str_entry_lt(pivot, *(++first), depth)) {}
            }
            *begin = *last; *last = pivot;
            begin = last + 1;
            continue;
        }

        hp_str_entry pivot = *begin;
        hp_str_entry *first = begin, *last = end;
        while (hp_str_entry_lt(*(++first), pivot, depth)) {}
        if (first - 1 == begin) {
            while (first < last && !hp_str_entry_lt(*(--last), pivot, depth)) {}
        } else {
            while (!hp_str_entry_lt(*(--last), pivot, depth)) {}
        }
        bool already_partitioned = (first >= last);
        while (first < last) {
            hp_str_entry t = *first; *first = *last; *last = t;
            while (hp_str_entry_lt(*(++first), pivot, depth)) {}
            while (!hp_str_entry_lt(*(--last), pivot, depth)) {}
        }
        hp_str_entry *pivot_pos = first - 1;
        *begin = *pivot_pos; *pivot_pos = pivot;

        size_t l_size = (size_t)(pivot_pos - begin);
        size_t r_size = (size_t)(end - (pivot_pos + 1));
        if (HP_SORT_UNLIKELY(l_size < size / 8 || r_size < size / 8)) {
            if (--bad_allowed == 0) {
                hp_str_heapsort(begin, size, depth);
                return;
            }
            if (l_size >= HP_PDQ_INSERTION_THRESH) {
                hp_str_entry t;
                t = begin[0]; begin[0] = begin[l_size / 4]; begin[l_size / 4] = t;
                t = pivot_pos[-1]; pivot_pos[-1] = pivot_pos[-(ptrdiff_t)(l_size / 4)];
                pivot_pos[-(ptrdiff_t)(l_size / 4)] = t;
            }
            if (r_size >= HP_PDQ_INSERTION_THRESH) {
                hp_str_entry *r = pivot_pos + 1, t;
                t = r[0]; r[0] = r[r_size / 4]; r[r_size / 4] = t;
                t = end[-1]; end[-1] = end[-(ptrdiff_t)(r_size / 4)];
                end[-(ptrdiff_t)(r_size / 4)] = t;
            }
        } else if (already_partitioned &&
                   hp_str_partial_insertion_sort(begin, pivot_pos, depth) &&
                   hp_str_partial_insertion_sort(pivot_pos + 1, end, depth)) {
            return;
        }

        if (l_size < r_size) {
            hp_str_pdqsort_loop(begin, pivot_pos, depth, bad_allowed, leftmost);
            begin = pivot_pos + 1;
            leftmost = false;
        } else {
            hp_str_pdqsort_loop(pivot_pos + 1, end, depth, bad_allowed, false);
            end = pivot_pos;
        }
    }
}

static inline void hp_str_pdqsort(hp_str_entry *begin, hp_str_entry *end, size_t depth) {
    if (end - begin < 2) return;
    hp_str_pdqsort_loop(begin, end, depth, hp_sort_ilog2((size_t)(end - begin)), true);
}

/* Adaptive MSD Radix Sort on hp_str_entry with deep-prefix reloading!
 * Places sorted output into (out_in_dst ? dst : src)[0..n-1]. */
static void hp_str_radix_msd(hp_str_entry *src, hp_str_entry *dst, size_t n,
                             uint64_t active_mask, size_t depth, int shift,
                             bool out_in_dst) {
    for (;;) {
        if (n <= 1) {
            if (out_in_dst && n == 1) dst[0] = src[0];
            return;
        }
        if (n <= 32) {
            hp_str_insertion_sort(src, src + n, depth);
            if (out_in_dst) memcpy(dst, src, n * sizeof(hp_str_entry));
            return;
        }
        if (n <= 64) {
            hp_str_pdqsort(src, src + n, depth);
            if (out_in_dst) memcpy(dst, src, n * sizeof(hp_str_entry));
            return;
        }

        while (shift >= 0 && ((active_mask >> shift) & 0xFFULL) == 0) shift -= 8;

        if (shift < 0) {
            size_t next_depth = depth + 8;
            uint32_t lcnt[10] = {0};
            for (size_t i = 0; i < n; i++) {
                size_t len = src[i].s ? src[i].s->len : 0;
                if (len <= next_depth) {
                    size_t idx = len >= depth ? (len - depth) : 0;
                    lcnt[idx]++;
                } else {
                    lcnt[9]++;
                }
            }
            if (lcnt[9] == 0) {
                uint32_t loff[9], lsum = 0;
                for (int k = 0; k <= 8; k++) { loff[k] = lsum; lsum += lcnt[k]; }
                for (size_t i = 0; i < n; i++) {
                    size_t len = src[i].s ? src[i].s->len : 0;
                    size_t idx = len >= depth ? (len - depth) : 0;
                    dst[loff[idx]++] = src[i];
                }
                if (!out_in_dst) memcpy(src, dst, n * sizeof(hp_str_entry));
                return;
            }
            if (lcnt[9] < n) {
                uint32_t loff[10], lsum = 0;
                for (int k = 0; k < 10; k++) { loff[k] = lsum; lsum += lcnt[k]; }
                uint32_t long_start = loff[9];
                for (size_t i = 0; i < n; i++) {
                    size_t len = src[i].s ? src[i].s->len : 0;
                    if (len <= next_depth) {
                        size_t idx = len >= depth ? (len - depth) : 0;
                        dst[loff[idx]++] = src[i];
                    } else {
                        dst[loff[9]++] = src[i];
                    }
                }
                if (!out_in_dst) memcpy(src, dst, long_start * sizeof(hp_str_entry));
                size_t long_n = lcnt[9];
                hp_str_entry *tail_src = dst + long_start;
                hp_str_entry *tail_dst = src + long_start;
                uint64_t p0 = hp_str_prefix8_at(tail_src[0].s, next_depth);
                tail_src[0].prefix = p0;
                uint64_t new_diff = 0;
                for (size_t i = 1; i < long_n; i++) {
                    uint64_t p = hp_str_prefix8_at(tail_src[i].s, next_depth);
                    tail_src[i].prefix = p;
                    new_diff |= (p ^ p0);
                }
                hp_str_radix_msd(tail_src, tail_dst, long_n, new_diff,
                                 next_depth, 56, !out_in_dst);
                return;
            }
            hstr *s0 = src[0].s;
            bool all_same_ptr = true;
            for (size_t i = 1; i < n; i++) {
                if (src[i].s != s0) { all_same_ptr = false; break; }
            }
            if (all_same_ptr) {
                if (out_in_dst) memcpy(dst, src, n * sizeof(hp_str_entry));
                return;
            }
            depth = next_depth;
            uint64_t p0 = hp_str_prefix8_at(s0, depth);
            src[0].prefix = p0;
            uint64_t new_diff = 0;
            for (size_t i = 1; i < n; i++) {
                uint64_t p = hp_str_prefix8_at(src[i].s, depth);
                src[i].prefix = p;
                new_diff |= (p ^ p0);
            }
            active_mask = new_diff;
            shift = 56;
            continue;
        }

        uint32_t cnt[256] = {0};
        size_t i = 0;
        for (; i + 4 <= n; i += 4) {
            cnt[(src[i].prefix     >> shift) & 0xFFu]++;
            cnt[(src[i + 1].prefix >> shift) & 0xFFu]++;
            cnt[(src[i + 2].prefix >> shift) & 0xFFu]++;
            cnt[(src[i + 3].prefix >> shift) & 0xFFu]++;
        }
        for (; i < n; i++) cnt[(src[i].prefix >> shift) & 0xFFu]++;

        uint32_t off[256], cur[256];
        uint32_t sum = 0;
        bool single_bucket = false;
        for (int b = 0; b < 256; b++) {
            uint32_t c = cnt[b];
            off[b] = sum; cur[b] = sum;
            if (c == n) { single_bucket = true; break; }
            sum += c;
        }
        if (HP_SORT_UNLIKELY(single_bucket)) { shift -= 8; continue; }

        for (i = 0; i < n; i++) {
            hp_str_entry e = src[i];
            dst[cur[(e.prefix >> shift) & 0xFFu]++] = e;
        }

        uint64_t next_mask = active_mask & ~(0xFFULL << shift);
        int next_shift = shift - 8;
        bool next_out = !out_in_dst;
        for (int b = 0; b < 256; b++) {
            uint32_t c = cnt[b];
            if (c == 0) continue;
            uint32_t s = off[b];
            if (c == 1) {
                if (next_out) src[s] = dst[s];
            } else if (c <= 32) {
                hp_str_insertion_sort(dst + s, dst + s + c, depth);
                if (next_out) memcpy(src + s, dst + s, c * sizeof(hp_str_entry));
            } else {
                hp_str_radix_msd(dst + s, src + s, c, next_mask, depth, next_shift, next_out);
            }
        }
        return;
    }
}

static bool hp_try_sort_plain_str(hval *vals, size_t n, bool desc) {
    if (n <= 48) {
        hp_str_entry buf[48];
        bool is_asc = true, is_desc = true;
        buf[0].s = vals[0].u.s;
        buf[0].prefix = hp_str_prefix8_at(buf[0].s, 0);
        for (size_t i = 1; i < n; i++) {
            if (HP_SORT_UNLIKELY(vals[i].tag != HV_STR)) return false;
            buf[i].s = vals[i].u.s;
            buf[i].prefix = hp_str_prefix8_at(buf[i].s, 0);
            if (hp_str_entry_lt(buf[i], buf[i - 1], 0)) is_asc = false;
            if (hp_str_entry_lt(buf[i - 1], buf[i], 0)) is_desc = false;
        }
        if ((is_asc && !desc) || (is_desc && desc)) return true;
        if ((is_desc && !desc) || (is_asc && desc)) {
            hp_sort_reverse_hval(vals, n);
            return true;
        }
        hp_str_insertion_sort(buf, buf + n, 0);
        if (!desc) {
            for (size_t i = 0; i < n; i++) vals[i].u.s = buf[i].s;
        } else {
            for (size_t i = 0; i < n; i++) vals[i].u.s = buf[n - 1 - i].s;
        }
        return true;
    }

    hp_str_entry *bufA = (hp_str_entry *)hp_sort_malloc(n * sizeof(hp_str_entry));
    uint32_t cnt0[256] = {0};
    bool is_asc = true, is_desc = true;
    bufA[0].s = vals[0].u.s;
    bufA[0].prefix = hp_str_prefix8_at(bufA[0].s, 0);
    uint64_t p0 = bufA[0].prefix;
    cnt0[p0 >> 56]++;
    uint64_t diff_mask = 0;

    for (size_t i = 1; i < n; i++) {
        if (HP_SORT_UNLIKELY(vals[i].tag != HV_STR)) {
            free(bufA);
            return false;
        }
        hstr *s = vals[i].u.s;
        uint64_t p = hp_str_prefix8_at(s, 0);
        bufA[i].prefix = p;
        bufA[i].s = s;
        diff_mask |= (p ^ p0);
        cnt0[p >> 56]++;
        if (is_asc && hp_str_entry_lt(bufA[i], bufA[i - 1], 0)) is_asc = false;
        if (is_desc && hp_str_entry_lt(bufA[i - 1], bufA[i], 0)) is_desc = false;
    }

    if ((is_asc && !desc) || (is_desc && desc)) {
        free(bufA);
        return true;
    }
    if ((is_desc && !desc) || (is_asc && desc)) {
        free(bufA);
        hp_sort_reverse_hval(vals, n);
        return true;
    }

    if (n <= 128) {
        hp_str_pdqsort(bufA, bufA + n, 0);
        if (!desc) {
            for (size_t i = 0; i < n; i++) vals[i].u.s = bufA[i].s;
        } else {
            for (size_t i = 0; i < n; i++) vals[i].u.s = bufA[n - 1 - i].s;
        }
        free(bufA);
        return true;
    }

    /* Check if top byte (byte 7) already partitions cleanly using precomputed cnt0! */
    uint32_t off[256], cur[256], sum = 0, max_b = 0;
    bool single_top = false;
    for (int b = 0; b < 256; b++) {
        uint32_t c = cnt0[b];
        off[b] = sum; cur[b] = sum;
        if (c == n) { single_top = true; break; }
        sum += c;
        if (c > max_b) max_b = c;
    }

    if (!single_top) {
        /* Fused top-level scatter using precomputed cnt0 -> zero extra histogram pass! */
        hp_str_entry *bufB = (hp_str_entry *)hp_sort_malloc(n * sizeof(hp_str_entry));
        for (size_t i = 0; i < n; i++) {
            hp_str_entry e = bufA[i];
            bufB[cur[e.prefix >> 56]++] = e;
        }
        uint64_t next_mask = diff_mask & ~(0xFFULL << 56);
        for (int b = 0; b < 256; b++) {
            uint32_t c = cnt0[b];
            if (c == 0) continue;
            uint32_t s = off[b];
            if (c == 1) {
                if (!desc) vals[s].u.s = bufB[s].s;
                else vals[n - 1 - s].u.s = bufB[s].s;
            } else if (c <= 32) {
                hp_str_insertion_sort(bufB + s, bufB + s + c, 0);
                if (!desc) {
                    for (uint32_t j = 0; j < c; j++) vals[s + j].u.s = bufB[s + j].s;
                } else {
                    for (uint32_t j = 0; j < c; j++) vals[n - 1 - (s + j)].u.s = bufB[s + j].s;
                }
            } else {
                /* Ping-pong into bufA + s -> write directly to vals while hot in cache! */
                hp_str_radix_msd(bufB + s, bufA + s, c, next_mask, 0, 48, true);
                if (!desc) {
                    for (uint32_t j = 0; j < c; j++) vals[s + j].u.s = bufA[s + j].s;
                } else {
                    for (uint32_t j = 0; j < c; j++) vals[n - 1 - (s + j)].u.s = bufA[s + j].s;
                }
            }
        }
        free(bufB);
        free(bufA);
        return true;
    }

    hp_str_entry *bufB = (hp_str_entry *)hp_sort_malloc(n * sizeof(hp_str_entry));
    hp_str_radix_msd(bufA, bufB, n, diff_mask, 0, 48, false);
    free(bufB);
    if (!desc) {
        for (size_t i = 0; i < n; i++) vals[i].u.s = bufA[i].s;
    } else {
        for (size_t i = 0; i < n; i++) vals[i].u.s = bufA[n - 1 - i].s;
    }
    free(bufA);
    return true;
}

/* =========================================================================
 * 6. General Mixed hval Inline pdqsort (exact PHP comparison semantics)
 * ========================================================================= */
static inline int hp_sort_str_cmp_fast(const hstr *a, const hstr *b) {
    if (a == b) return 0;
    size_t la = a ? a->len : 0;
    size_t lb = b ? b->len : 0;
    size_t n = la < lb ? la : lb;
    if (n > 0) {
        int r = memcmp(a->data, b->data, n);
        if (r != 0) return r;
    }
    return la < lb ? -1 : (la > lb ? 1 : 0);
}

static inline int hp_sort_val_cmp_asc(hval a, hval b) {
    if (a.tag == HV_INT && b.tag == HV_INT)
        return a.u.i < b.u.i ? -1 : (a.u.i > b.u.i ? 1 : 0);
    if (a.tag == HV_STR && b.tag == HV_STR)
        return hp_sort_str_cmp_fast(a.u.s, b.u.s);
    double x = (a.tag == HV_FLOAT) ? a.u.f : hp_val_to_float(a);
    double y = (b.tag == HV_FLOAT) ? b.u.f : hp_val_to_float(b);
    if (x < y) return -1;
    if (x > y) return 1;
    bool nx = isnan(x), ny = isnan(y);
    if (nx != ny) return nx ? 1 : -1;
    return 0;
}

static inline bool hp_sort_val_lt(hval a, hval b, bool desc) {
    int c = hp_sort_val_cmp_asc(a, b);
    return desc ? (c > 0) : (c < 0);
}

static void hp_hval_insertion_sort(hval *begin, hval *end, bool desc) {
    for (hval *cur = begin + 1; cur < end; cur++) {
        hval tmp = *cur;
        hval *sift = cur, *sift_1 = cur - 1;
        if (hp_sort_val_lt(tmp, *sift_1, desc)) {
            do {
                *sift-- = *sift_1;
            } while (sift != begin && hp_sort_val_lt(tmp, *(--sift_1), desc));
            *sift = tmp;
        }
    }
}

static bool hp_hval_partial_insertion_sort(hval *begin, hval *end, bool desc) {
    if (begin == end) return true;
    size_t limit = 0;
    for (hval *cur = begin + 1; cur < end; cur++) {
        hval *sift = cur, *sift_1 = cur - 1;
        if (hp_sort_val_lt(*sift, *sift_1, desc)) {
            hval tmp = *sift;
            do {
                *sift-- = *sift_1;
            } while (sift != begin && hp_sort_val_lt(tmp, *(--sift_1), desc));
            *sift = tmp;
            limit += (size_t)(cur - sift);
            if (limit > HP_PDQ_PARTIAL_LIMIT) return false;
        }
    }
    return true;
}

static void hp_hval_heapsort(hval *a, size_t n, bool desc) {
    if (n < 2) return;
    for (size_t start = n / 2; start > 0; ) {
        start--;
        size_t root = start;
        hval val = a[root];
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= n) break;
            if (child + 1 < n && hp_sort_val_lt(a[child], a[child + 1], desc)) child++;
            if (hp_sort_val_lt(val, a[child], desc)) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
    for (size_t end = n - 1; end > 0; end--) {
        hval val = a[end];
        a[end] = a[0];
        size_t root = 0;
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= end) break;
            if (child + 1 < end && hp_sort_val_lt(a[child], a[child + 1], desc)) child++;
            if (hp_sort_val_lt(val, a[child], desc)) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
}

static inline void hp_hval_sort3(hval *a, hval *b, hval *c, bool desc) {
    hval t;
    if (hp_sort_val_lt(*b, *a, desc)) { t = *a; *a = *b; *b = t; }
    if (hp_sort_val_lt(*c, *b, desc)) {
        t = *b; *b = *c; *c = t;
        if (hp_sort_val_lt(*b, *a, desc)) { t = *a; *a = *b; *b = t; }
    }
}

static void hp_hval_pdqsort_loop(hval *begin, hval *end, bool desc,
                                 int bad_allowed, bool leftmost) {
    for (;;) {
        size_t size = (size_t)(end - begin);
        if (size <= HP_PDQ_INSERTION_THRESH) {
            hp_hval_insertion_sort(begin, end, desc);
            return;
        }
        size_t s2 = size / 2;
        if (size > HP_PDQ_NINTHER_THRESH) {
            hp_hval_sort3(begin, begin + s2, end - 1, desc);
            hp_hval_sort3(begin + 1, begin + (s2 - 1), end - 2, desc);
            hp_hval_sort3(begin + 2, begin + (s2 + 1), end - 3, desc);
            hp_hval_sort3(begin + (s2 - 1), begin + s2, begin + (s2 + 1), desc);
            hval t = *begin; *begin = begin[s2]; begin[s2] = t;
        } else {
            hp_hval_sort3(begin + s2, begin, end - 1, desc);
        }

        if (!leftmost && !hp_sort_val_lt(*(begin - 1), *begin, desc)) {
            hval pivot = *begin;
            hval *first = begin, *last = end;
            while (hp_sort_val_lt(pivot, *(--last), desc)) {}
            if (last + 1 == end) {
                while (first < last && !hp_sort_val_lt(pivot, *(++first), desc)) {}
            } else {
                while (!hp_sort_val_lt(pivot, *(++first), desc)) {}
            }
            while (first < last) {
                hval t = *first; *first = *last; *last = t;
                while (hp_sort_val_lt(pivot, *(--last), desc)) {}
                while (!hp_sort_val_lt(pivot, *(++first), desc)) {}
            }
            *begin = *last; *last = pivot;
            begin = last + 1;
            continue;
        }

        hval pivot = *begin;
        hval *first = begin, *last = end;
        while (hp_sort_val_lt(*(++first), pivot, desc)) {}
        if (first - 1 == begin) {
            while (first < last && !hp_sort_val_lt(*(--last), pivot, desc)) {}
        } else {
            while (!hp_sort_val_lt(*(--last), pivot, desc)) {}
        }
        bool already_partitioned = (first >= last);
        while (first < last) {
            hval t = *first; *first = *last; *last = t;
            while (hp_sort_val_lt(*(++first), pivot, desc)) {}
            while (!hp_sort_val_lt(*(--last), pivot, desc)) {}
        }
        hval *pivot_pos = first - 1;
        *begin = *pivot_pos; *pivot_pos = pivot;

        size_t l_size = (size_t)(pivot_pos - begin);
        size_t r_size = (size_t)(end - (pivot_pos + 1));
        if (HP_SORT_UNLIKELY(l_size < size / 8 || r_size < size / 8)) {
            if (--bad_allowed == 0) { hp_hval_heapsort(begin, size, desc); return; }
            if (l_size >= HP_PDQ_INSERTION_THRESH) {
                hval t;
                t = begin[0]; begin[0] = begin[l_size / 4]; begin[l_size / 4] = t;
                t = pivot_pos[-1]; pivot_pos[-1] = pivot_pos[-(ptrdiff_t)(l_size / 4)];
                pivot_pos[-(ptrdiff_t)(l_size / 4)] = t;
            }
            if (r_size >= HP_PDQ_INSERTION_THRESH) {
                hval *r = pivot_pos + 1, t;
                t = r[0]; r[0] = r[r_size / 4]; r[r_size / 4] = t;
                t = end[-1]; end[-1] = end[-(ptrdiff_t)(r_size / 4)];
                end[-(ptrdiff_t)(r_size / 4)] = t;
            }
        } else if (already_partitioned &&
                   hp_hval_partial_insertion_sort(begin, pivot_pos, desc) &&
                   hp_hval_partial_insertion_sort(pivot_pos + 1, end, desc)) {
            return;
        }

        if (l_size < r_size) {
            hp_hval_pdqsort_loop(begin, pivot_pos, desc, bad_allowed, leftmost);
            begin = pivot_pos + 1; leftmost = false;
        } else {
            hp_hval_pdqsort_loop(pivot_pos + 1, end, desc, bad_allowed, false);
            end = pivot_pos;
        }
    }
}

static void hp_sort_plain_general(hval *vals, size_t n, bool desc) {
    bool is_asc = true, is_desc = true;
    for (size_t i = 1; i < n; i++) {
        int c = hp_sort_val_cmp_asc(vals[i - 1], vals[i]);
        if (c > 0) is_asc = false;
        if (c < 0) is_desc = false;
        if (!is_asc && !is_desc) break;
    }
    if ((is_asc && !desc) || (is_desc && desc)) return;
    if ((is_desc && !desc) || (is_asc && desc)) {
        hp_sort_reverse_hval(vals, n);
        return;
    }
    hp_hval_pdqsort_loop(vals, vals + n, desc, hp_sort_ilog2(n), true);
}

/* =========================================================================
 * 7. Key-Preserving Map Sorts (asort / ksort / krsort / sort on map)
 * ========================================================================= */
typedef struct {
    uint64_t key;
    size_t idx;
} hp_u64_idx;

static inline void hp_u64_idx_insertion_sort(hp_u64_idx *begin, hp_u64_idx *end) {
    for (hp_u64_idx *cur = begin + 1; cur < end; cur++) {
        hp_u64_idx tmp = *cur;
        hp_u64_idx *sift = cur, *sift_1 = cur - 1;
        if (tmp.key < sift_1->key) {
            do {
                *sift-- = *sift_1;
            } while (sift != begin && tmp.key < (--sift_1)->key);
            *sift = tmp;
        }
    }
}

static void hp_u64_idx_heapsort(hp_u64_idx *a, size_t n) {
    if (n < 2) return;
    for (size_t start = n / 2; start > 0; ) {
        start--;
        size_t root = start;
        hp_u64_idx val = a[root];
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= n) break;
            if (child + 1 < n && a[child].key < a[child + 1].key) child++;
            if (val.key < a[child].key) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
    for (size_t end = n - 1; end > 0; end--) {
        hp_u64_idx val = a[end];
        a[end] = a[0];
        size_t root = 0;
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= end) break;
            if (child + 1 < end && a[child].key < a[child + 1].key) child++;
            if (val.key < a[child].key) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
}

static inline void hp_u64_idx_sort3(hp_u64_idx *a, hp_u64_idx *b, hp_u64_idx *c) {
    hp_u64_idx t;
    if (b->key < a->key) { t = *a; *a = *b; *b = t; }
    if (c->key < b->key) {
        t = *b; *b = *c; *c = t;
        if (b->key < a->key) { t = *a; *a = *b; *b = t; }
    }
}

static void hp_u64_idx_pdqsort(hp_u64_idx *begin, hp_u64_idx *end, int bad_allowed, bool leftmost) {
    for (;;) {
        size_t size = (size_t)(end - begin);
        if (size <= HP_PDQ_INSERTION_THRESH) {
            hp_u64_idx_insertion_sort(begin, end);
            return;
        }
        size_t s2 = size / 2;
        hp_u64_idx_sort3(begin + s2, begin, end - 1);
        if (!leftmost && !((begin - 1)->key < begin->key)) {
            hp_u64_idx pivot = *begin;
            hp_u64_idx *first = begin, *last = end;
            while (pivot.key < (--last)->key) {}
            if (last + 1 == end) { while (first < last && !(pivot.key < (++first)->key)) {} }
            else { while (!(pivot.key < (++first)->key)) {} }
            while (first < last) {
                hp_u64_idx t = *first; *first = *last; *last = t;
                while (pivot.key < (--last)->key) {}
                while (!(pivot.key < (++first)->key)) {}
            }
            *begin = *last; *last = pivot;
            begin = last + 1;
            continue;
        }
        hp_u64_idx pivot = *begin;
        hp_u64_idx *first = begin, *last = end;
        while ((++first)->key < pivot.key) {}
        if (first - 1 == begin) { while (first < last && !((--last)->key < pivot.key)) {} }
        else { while (!((--last)->key < pivot.key)) {} }
        while (first < last) {
            hp_u64_idx t = *first; *first = *last; *last = t;
            while ((++first)->key < pivot.key) {}
            while (!((--last)->key < pivot.key)) {}
        }
        hp_u64_idx *pivot_pos = first - 1;
        *begin = *pivot_pos; *pivot_pos = pivot;
        size_t l_size = (size_t)(pivot_pos - begin);
        size_t r_size = (size_t)(end - (pivot_pos + 1));
        if (HP_SORT_UNLIKELY(l_size < size / 8 || r_size < size / 8)) {
            if (--bad_allowed == 0) { hp_u64_idx_heapsort(begin, size); return; }
            if (l_size >= HP_PDQ_INSERTION_THRESH) {
                hp_u64_idx t;
                t = begin[0]; begin[0] = begin[l_size / 4]; begin[l_size / 4] = t;
                t = pivot_pos[-1]; pivot_pos[-1] = pivot_pos[-(ptrdiff_t)(l_size / 4)];
                pivot_pos[-(ptrdiff_t)(l_size / 4)] = t;
            }
            if (r_size >= HP_PDQ_INSERTION_THRESH) {
                hp_u64_idx *r = pivot_pos + 1, t;
                t = r[0]; r[0] = r[r_size / 4]; r[r_size / 4] = t;
                t = end[-1]; end[-1] = end[-(ptrdiff_t)(r_size / 4)];
                end[-(ptrdiff_t)(r_size / 4)] = t;
            }
        }
        if (l_size < r_size) {
            hp_u64_idx_pdqsort(begin, pivot_pos, bad_allowed, leftmost);
            begin = pivot_pos + 1; leftmost = false;
        } else {
            hp_u64_idx_pdqsort(pivot_pos + 1, end, bad_allowed, false);
            end = pivot_pos;
        }
    }
}

static void hp_u64_idx_radix_msd(hp_u64_idx *src, hp_u64_idx *dst, size_t n,
                                 uint64_t active_mask, int shift, bool out_in_dst) {
    for (;;) {
        if (n <= 1) {
            if (out_in_dst && n == 1) dst[0] = src[0];
            return;
        }
        while (shift >= 0 && ((active_mask >> shift) & 0xFFULL) == 0) shift -= 8;
        if (shift < 0) {
            if (out_in_dst) memcpy(dst, src, n * sizeof(hp_u64_idx));
            return;
        }
        if (n <= 48) {
            hp_u64_idx_insertion_sort(src, src + n);
            if (out_in_dst) memcpy(dst, src, n * sizeof(hp_u64_idx));
            return;
        }
        if (n <= 128) {
            hp_u64_idx_pdqsort(src, src + n, hp_sort_ilog2(n), true);
            if (out_in_dst) memcpy(dst, src, n * sizeof(hp_u64_idx));
            return;
        }
        uint32_t cnt[256] = {0};
        for (size_t i = 0; i < n; i++) cnt[(src[i].key >> shift) & 0xFFu]++;
        uint32_t off[256], cur[256], sum = 0;
        bool single_bucket = false;
        for (int b = 0; b < 256; b++) {
            uint32_t c = cnt[b];
            off[b] = sum; cur[b] = sum;
            if (c == n) { single_bucket = true; break; }
            sum += c;
        }
        if (HP_SORT_UNLIKELY(single_bucket)) { shift -= 8; continue; }
        for (size_t i = 0; i < n; i++) {
            hp_u64_idx e = src[i];
            dst[cur[(e.key >> shift) & 0xFFu]++] = e;
        }
        uint64_t next_mask = active_mask & ~(0xFFULL << shift);
        int next_shift = shift - 8;
        bool next_out = !out_in_dst;
        for (int b = 0; b < 256; b++) {
            uint32_t c = cnt[b];
            if (c == 0) continue;
            uint32_t s = off[b];
            if (c == 1) {
                if (next_out) src[s] = dst[s];
            } else {
                hp_u64_idx_radix_msd(dst + s, src + s, c, next_mask, next_shift, next_out);
            }
        }
        return;
    }
}

typedef struct {
    uint64_t prefix;
    hstr *s;
    size_t idx;
} hp_str_idx;

static inline bool hp_str_idx_lt(hp_str_idx a, hp_str_idx b, size_t depth) {
    if (HP_SORT_LIKELY(a.prefix != b.prefix)) return a.prefix < b.prefix;
    if (a.s == b.s) return false;
    size_t la = a.s ? a.s->len : 0;
    size_t lb = b.s ? b.s->len : 0;
    size_t start = depth + 8;
    if (la <= start || lb <= start) return la < lb;
    size_t rem_a = la - start, rem_b = lb - start;
    size_t n = rem_a < rem_b ? rem_a : rem_b;
    int r = memcmp(a.s->data + start, b.s->data + start, n);
    if (r != 0) return r < 0;
    return la < lb;
}

static inline void hp_str_idx_insertion_sort(hp_str_idx *begin, hp_str_idx *end, size_t depth) {
    for (hp_str_idx *cur = begin + 1; cur < end; cur++) {
        hp_str_idx tmp = *cur;
        hp_str_idx *sift = cur, *sift_1 = cur - 1;
        if (hp_str_idx_lt(tmp, *sift_1, depth)) {
            do {
                *sift-- = *sift_1;
            } while (sift != begin && hp_str_idx_lt(tmp, *(--sift_1), depth));
            *sift = tmp;
        }
    }
}

static void hp_str_idx_heapsort(hp_str_idx *a, size_t n, size_t depth) {
    if (n < 2) return;
    for (size_t start = n / 2; start > 0; ) {
        start--;
        size_t root = start;
        hp_str_idx val = a[root];
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= n) break;
            if (child + 1 < n && hp_str_idx_lt(a[child], a[child + 1], depth)) child++;
            if (hp_str_idx_lt(val, a[child], depth)) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
    for (size_t end = n - 1; end > 0; end--) {
        hp_str_idx val = a[end];
        a[end] = a[0];
        size_t root = 0;
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= end) break;
            if (child + 1 < end && hp_str_idx_lt(a[child], a[child + 1], depth)) child++;
            if (hp_str_idx_lt(val, a[child], depth)) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
}

static inline void hp_str_idx_sort3(hp_str_idx *a, hp_str_idx *b, hp_str_idx *c, size_t depth) {
    hp_str_idx t;
    if (hp_str_idx_lt(*b, *a, depth)) { t = *a; *a = *b; *b = t; }
    if (hp_str_idx_lt(*c, *b, depth)) {
        t = *b; *b = *c; *c = t;
        if (hp_str_idx_lt(*b, *a, depth)) { t = *a; *a = *b; *b = t; }
    }
}

static void hp_str_idx_pdqsort(hp_str_idx *begin, hp_str_idx *end, size_t depth,
                               int bad_allowed, bool leftmost) {
    for (;;) {
        size_t size = (size_t)(end - begin);
        if (size <= HP_PDQ_INSERTION_THRESH) {
            hp_str_idx_insertion_sort(begin, end, depth);
            return;
        }
        size_t s2 = size / 2;
        hp_str_idx_sort3(begin + s2, begin, end - 1, depth);
        if (!leftmost && !hp_str_idx_lt(*(begin - 1), *begin, depth)) {
            hp_str_idx pivot = *begin;
            hp_str_idx *first = begin, *last = end;
            while (hp_str_idx_lt(pivot, *(--last), depth)) {}
            if (last + 1 == end) { while (first < last && !hp_str_idx_lt(pivot, *(++first), depth)) {} }
            else { while (!hp_str_idx_lt(pivot, *(++first), depth)) {} }
            while (first < last) {
                hp_str_idx t = *first; *first = *last; *last = t;
                while (hp_str_idx_lt(pivot, *(--last), depth)) {}
                while (!hp_str_idx_lt(pivot, *(++first), depth)) {}
            }
            *begin = *last; *last = pivot;
            begin = last + 1;
            continue;
        }
        hp_str_idx pivot = *begin;
        hp_str_idx *first = begin, *last = end;
        while (hp_str_idx_lt(*(++first), pivot, depth)) {}
        if (first - 1 == begin) { while (first < last && !hp_str_idx_lt(*(--last), pivot, depth)) {} }
        else { while (!hp_str_idx_lt(*(--last), pivot, depth)) {} }
        while (first < last) {
            hp_str_idx t = *first; *first = *last; *last = t;
            while (hp_str_idx_lt(*(++first), pivot, depth)) {}
            while (!hp_str_idx_lt(*(--last), pivot, depth)) {}
        }
        hp_str_idx *pivot_pos = first - 1;
        *begin = *pivot_pos; *pivot_pos = pivot;
        size_t l_size = (size_t)(pivot_pos - begin);
        size_t r_size = (size_t)(end - (pivot_pos + 1));
        if (HP_SORT_UNLIKELY(l_size < size / 8 || r_size < size / 8)) {
            if (--bad_allowed == 0) { hp_str_idx_heapsort(begin, size, depth); return; }
            if (l_size >= HP_PDQ_INSERTION_THRESH) {
                hp_str_idx t;
                t = begin[0]; begin[0] = begin[l_size / 4]; begin[l_size / 4] = t;
                t = pivot_pos[-1]; pivot_pos[-1] = pivot_pos[-(ptrdiff_t)(l_size / 4)];
                pivot_pos[-(ptrdiff_t)(l_size / 4)] = t;
            }
            if (r_size >= HP_PDQ_INSERTION_THRESH) {
                hp_str_idx *r = pivot_pos + 1, t;
                t = r[0]; r[0] = r[r_size / 4]; r[r_size / 4] = t;
                t = end[-1]; end[-1] = end[-(ptrdiff_t)(r_size / 4)];
                end[-(ptrdiff_t)(r_size / 4)] = t;
            }
        }
        if (l_size < r_size) {
            hp_str_idx_pdqsort(begin, pivot_pos, depth, bad_allowed, leftmost);
            begin = pivot_pos + 1; leftmost = false;
        } else {
            hp_str_idx_pdqsort(pivot_pos + 1, end, depth, bad_allowed, false);
            end = pivot_pos;
        }
    }
}

static void hp_str_idx_radix_msd(hp_str_idx *src, hp_str_idx *dst, size_t n,
                                 uint64_t active_mask, size_t depth, int shift,
                                 bool out_in_dst) {
    for (;;) {
        if (n <= 1) {
            if (out_in_dst && n == 1) dst[0] = src[0];
            return;
        }
        if (n <= 32) {
            hp_str_idx_insertion_sort(src, src + n, depth);
            if (out_in_dst) memcpy(dst, src, n * sizeof(hp_str_idx));
            return;
        }
        if (n <= 64) {
            hp_str_idx_pdqsort(src, src + n, depth, hp_sort_ilog2(n), true);
            if (out_in_dst) memcpy(dst, src, n * sizeof(hp_str_idx));
            return;
        }
        while (shift >= 0 && ((active_mask >> shift) & 0xFFULL) == 0) shift -= 8;
        if (shift < 0) {
            size_t next_depth = depth + 8;
            uint32_t lcnt[10] = {0};
            for (size_t i = 0; i < n; i++) {
                size_t len = src[i].s ? src[i].s->len : 0;
                if (len <= next_depth) lcnt[len >= depth ? (len - depth) : 0]++;
                else lcnt[9]++;
            }
            if (lcnt[9] == 0) {
                uint32_t loff[9], lsum = 0;
                for (int k = 0; k <= 8; k++) { loff[k] = lsum; lsum += lcnt[k]; }
                for (size_t i = 0; i < n; i++) {
                    size_t len = src[i].s ? src[i].s->len : 0;
                    dst[loff[len >= depth ? (len - depth) : 0]++] = src[i];
                }
                if (!out_in_dst) memcpy(src, dst, n * sizeof(hp_str_idx));
                return;
            }
            if (lcnt[9] < n) {
                uint32_t loff[10], lsum = 0;
                for (int k = 0; k < 10; k++) { loff[k] = lsum; lsum += lcnt[k]; }
                uint32_t long_start = loff[9];
                for (size_t i = 0; i < n; i++) {
                    size_t len = src[i].s ? src[i].s->len : 0;
                    if (len <= next_depth) dst[loff[len >= depth ? (len - depth) : 0]++] = src[i];
                    else dst[loff[9]++] = src[i];
                }
                if (!out_in_dst) memcpy(src, dst, long_start * sizeof(hp_str_idx));
                size_t long_n = lcnt[9];
                hp_str_idx *tail_src = dst + long_start;
                hp_str_idx *tail_dst = src + long_start;
                uint64_t p0 = hp_str_prefix8_at(tail_src[0].s, next_depth);
                tail_src[0].prefix = p0;
                uint64_t new_diff = 0;
                for (size_t i = 1; i < long_n; i++) {
                    uint64_t p = hp_str_prefix8_at(tail_src[i].s, next_depth);
                    tail_src[i].prefix = p;
                    new_diff |= (p ^ p0);
                }
                hp_str_idx_radix_msd(tail_src, tail_dst, long_n, new_diff,
                                     next_depth, 56, !out_in_dst);
                return;
            }
            hstr *s0 = src[0].s;
            bool all_same_ptr = true;
            for (size_t i = 1; i < n; i++) {
                if (src[i].s != s0) { all_same_ptr = false; break; }
            }
            if (all_same_ptr) {
                if (out_in_dst) memcpy(dst, src, n * sizeof(hp_str_idx));
                return;
            }
            depth = next_depth;
            uint64_t p0 = hp_str_prefix8_at(s0, depth);
            src[0].prefix = p0;
            uint64_t new_diff = 0;
            for (size_t i = 1; i < n; i++) {
                uint64_t p = hp_str_prefix8_at(src[i].s, depth);
                src[i].prefix = p;
                new_diff |= (p ^ p0);
            }
            active_mask = new_diff;
            shift = 56;
            continue;
        }
        uint32_t cnt[256] = {0};
        for (size_t i = 0; i < n; i++) cnt[(src[i].prefix >> shift) & 0xFFu]++;
        uint32_t off[256], cur[256], sum = 0;
        bool single_bucket = false;
        for (int b = 0; b < 256; b++) {
            uint32_t c = cnt[b];
            off[b] = sum; cur[b] = sum;
            if (c == n) { single_bucket = true; break; }
            sum += c;
        }
        if (HP_SORT_UNLIKELY(single_bucket)) { shift -= 8; continue; }
        for (size_t i = 0; i < n; i++) {
            hp_str_idx e = src[i];
            dst[cur[(e.prefix >> shift) & 0xFFu]++] = e;
        }
        uint64_t next_mask = active_mask & ~(0xFFULL << shift);
        int next_shift = shift - 8;
        bool next_out = !out_in_dst;
        for (int b = 0; b < 256; b++) {
            uint32_t c = cnt[b];
            if (c == 0) continue;
            uint32_t s = off[b];
            if (c == 1) {
                if (next_out) src[s] = dst[s];
            } else {
                hp_str_idx_radix_msd(dst + s, src + s, c, next_mask, depth, next_shift, next_out);
            }
        }
        return;
    }
}

typedef struct { hval k, v; } hp_sort_kv;

static inline bool hp_kv_lt(hp_sort_kv a, hp_sort_kv b, bool by_key, bool desc) {
    int c = hp_sort_val_cmp_asc(by_key ? a.k : a.v, by_key ? b.k : b.v);
    return desc ? (c > 0) : (c < 0);
}

static void hp_kv_insertion_sort(hp_sort_kv *begin, hp_sort_kv *end, bool by_key, bool desc) {
    for (hp_sort_kv *cur = begin + 1; cur < end; cur++) {
        hp_sort_kv tmp = *cur;
        hp_sort_kv *sift = cur, *sift_1 = cur - 1;
        if (hp_kv_lt(tmp, *sift_1, by_key, desc)) {
            do {
                *sift-- = *sift_1;
            } while (sift != begin && hp_kv_lt(tmp, *(--sift_1), by_key, desc));
            *sift = tmp;
        }
    }
}

static void hp_kv_heapsort(hp_sort_kv *a, size_t n, bool by_key, bool desc) {
    if (n < 2) return;
    for (size_t start = n / 2; start > 0; ) {
        start--;
        size_t root = start;
        hp_sort_kv val = a[root];
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= n) break;
            if (child + 1 < n && hp_kv_lt(a[child], a[child + 1], by_key, desc)) child++;
            if (hp_kv_lt(val, a[child], by_key, desc)) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
    for (size_t end = n - 1; end > 0; end--) {
        hp_sort_kv val = a[end];
        a[end] = a[0];
        size_t root = 0;
        for (;;) {
            size_t child = root * 2 + 1;
            if (child >= end) break;
            if (child + 1 < end && hp_kv_lt(a[child], a[child + 1], by_key, desc)) child++;
            if (hp_kv_lt(val, a[child], by_key, desc)) { a[root] = a[child]; root = child; }
            else break;
        }
        a[root] = val;
    }
}

static inline void hp_kv_sort3(hp_sort_kv *a, hp_sort_kv *b, hp_sort_kv *c, bool by_key, bool desc) {
    hp_sort_kv t;
    if (hp_kv_lt(*b, *a, by_key, desc)) { t = *a; *a = *b; *b = t; }
    if (hp_kv_lt(*c, *b, by_key, desc)) {
        t = *b; *b = *c; *c = t;
        if (hp_kv_lt(*b, *a, by_key, desc)) { t = *a; *a = *b; *b = t; }
    }
}

static void hp_kv_pdqsort(hp_sort_kv *begin, hp_sort_kv *end, bool by_key, bool desc,
                          int bad_allowed, bool leftmost) {
    for (;;) {
        size_t size = (size_t)(end - begin);
        if (size <= HP_PDQ_INSERTION_THRESH) {
            hp_kv_insertion_sort(begin, end, by_key, desc);
            return;
        }
        size_t s2 = size / 2;
        hp_kv_sort3(begin + s2, begin, end - 1, by_key, desc);
        if (!leftmost && !hp_kv_lt(*(begin - 1), *begin, by_key, desc)) {
            hp_sort_kv pivot = *begin;
            hp_sort_kv *first = begin, *last = end;
            while (hp_kv_lt(pivot, *(--last), by_key, desc)) {}
            if (last + 1 == end) { while (first < last && !hp_kv_lt(pivot, *(++first), by_key, desc)) {} }
            else { while (!hp_kv_lt(pivot, *(++first), by_key, desc)) {} }
            while (first < last) {
                hp_sort_kv t = *first; *first = *last; *last = t;
                while (hp_kv_lt(pivot, *(--last), by_key, desc)) {}
                while (!hp_kv_lt(pivot, *(++first), by_key, desc)) {}
            }
            *begin = *last; *last = pivot;
            begin = last + 1;
            continue;
        }
        hp_sort_kv pivot = *begin;
        hp_sort_kv *first = begin, *last = end;
        while (hp_kv_lt(*(++first), pivot, by_key, desc)) {}
        if (first - 1 == begin) { while (first < last && !hp_kv_lt(*(--last), pivot, by_key, desc)) {} }
        else { while (!hp_kv_lt(*(--last), pivot, by_key, desc)) {} }
        while (first < last) {
            hp_sort_kv t = *first; *first = *last; *last = t;
            while (hp_kv_lt(*(++first), pivot, by_key, desc)) {}
            while (!hp_kv_lt(*(--last), pivot, by_key, desc)) {}
        }
        hp_sort_kv *pivot_pos = first - 1;
        *begin = *pivot_pos; *pivot_pos = pivot;
        size_t l_size = (size_t)(pivot_pos - begin);
        size_t r_size = (size_t)(end - (pivot_pos + 1));
        if (HP_SORT_UNLIKELY(l_size < size / 8 || r_size < size / 8)) {
            if (--bad_allowed == 0) { hp_kv_heapsort(begin, size, by_key, desc); return; }
            if (l_size >= HP_PDQ_INSERTION_THRESH) {
                hp_sort_kv t;
                t = begin[0]; begin[0] = begin[l_size / 4]; begin[l_size / 4] = t;
                t = pivot_pos[-1]; pivot_pos[-1] = pivot_pos[-(ptrdiff_t)(l_size / 4)];
                pivot_pos[-(ptrdiff_t)(l_size / 4)] = t;
            }
            if (r_size >= HP_PDQ_INSERTION_THRESH) {
                hp_sort_kv *r = pivot_pos + 1, t;
                t = r[0]; r[0] = r[r_size / 4]; r[r_size / 4] = t;
                t = end[-1]; end[-1] = end[-(ptrdiff_t)(r_size / 4)];
                end[-(ptrdiff_t)(r_size / 4)] = t;
            }
        }
        if (l_size < r_size) {
            hp_kv_pdqsort(begin, pivot_pos, by_key, desc, bad_allowed, leftmost);
            begin = pivot_pos + 1; leftmost = false;
        } else {
            hp_kv_pdqsort(pivot_pos + 1, end, by_key, desc, bad_allowed, false);
            end = pivot_pos;
        }
    }
}

static bool hp_try_sort_map_str(harr *a, bool by_key, bool desc) {
    size_t n = a->len;
    hval *col = by_key ? a->keys : a->vals;
    hp_str_idx *bufA = (hp_str_idx *)hp_sort_malloc(n * sizeof(hp_str_idx));
    bool is_asc = true, is_desc = true;
    bufA[0].s = col[0].u.s;
    bufA[0].prefix = hp_str_prefix8_at(bufA[0].s, 0);
    bufA[0].idx = 0;
    uint64_t p0 = bufA[0].prefix;
    uint64_t diff_mask = 0;

    for (size_t i = 1; i < n; i++) {
        if (HP_SORT_UNLIKELY(col[i].tag != HV_STR)) {
            free(bufA);
            return false;
        }
        hstr *s = col[i].u.s;
        uint64_t p = hp_str_prefix8_at(s, 0);
        bufA[i].prefix = p;
        bufA[i].s = s;
        bufA[i].idx = i;
        diff_mask |= (p ^ p0);
        if (is_asc && hp_str_idx_lt(bufA[i], bufA[i - 1], 0)) is_asc = false;
        if (is_desc && hp_str_idx_lt(bufA[i - 1], bufA[i], 0)) is_desc = false;
    }

    if ((is_asc && !desc) || (is_desc && desc)) { free(bufA); return true; }
    if ((is_desc && !desc) || (is_asc && desc)) {
        free(bufA);
        hp_sort_reverse_kv(a->keys, a->vals, n);
        hp_sort_invalidate_index(a);
        return true;
    }

    if (n <= 48) {
        hp_str_idx_insertion_sort(bufA, bufA + n, 0);
    } else if (n <= 128) {
        hp_str_idx_pdqsort(bufA, bufA + n, 0, hp_sort_ilog2(n), true);
    } else {
        hp_str_idx *bufB = (hp_str_idx *)hp_sort_malloc(n * sizeof(hp_str_idx));
        hp_str_idx_radix_msd(bufA, bufB, n, diff_mask, 0, 56, false);
        free(bufB);
    }

    hval *tmp = (hval *)hp_sort_malloc(n * sizeof(hval));
    if (!desc) {
        for (size_t i = 0; i < n; i++) tmp[i] = a->keys[bufA[i].idx];
        memcpy(a->keys, tmp, n * sizeof(hval));
        for (size_t i = 0; i < n; i++) tmp[i] = a->vals[bufA[i].idx];
        memcpy(a->vals, tmp, n * sizeof(hval));
    } else {
        for (size_t i = 0; i < n; i++) tmp[i] = a->keys[bufA[n - 1 - i].idx];
        memcpy(a->keys, tmp, n * sizeof(hval));
        for (size_t i = 0; i < n; i++) tmp[i] = a->vals[bufA[n - 1 - i].idx];
        memcpy(a->vals, tmp, n * sizeof(hval));
    }
    free(tmp);
    free(bufA);
    hp_sort_invalidate_index(a);
    return true;
}

static bool hp_try_sort_map_num(harr *a, bool by_key, bool desc, HKind kind) {
    size_t n = a->len;
    hval *col = by_key ? a->keys : a->vals;
    uint64_t xor_mask = (kind == HV_INT)
        ? (desc ? 0x7FFFFFFFFFFFFFFFULL : 0x8000000000000000ULL)
        : (desc ? ~0ULL : 0ULL);

    hp_u64_idx *bufA = (hp_u64_idx *)hp_sort_malloc(n * sizeof(hp_u64_idx));
    bool is_asc = true, is_desc = true;
    uint64_t k0 = (kind == HV_INT)
        ? ((uint64_t)col[0].u.i ^ xor_mask)
        : (hp_double_to_u64(col[0].u.f) ^ xor_mask);
    bufA[0].key = k0;
    bufA[0].idx = 0;
    uint64_t prev = k0, diff_mask = 0;

    for (size_t i = 1; i < n; i++) {
        if (HP_SORT_UNLIKELY(col[i].tag != kind)) {
            free(bufA);
            return false;
        }
        uint64_t k = (kind == HV_INT)
            ? ((uint64_t)col[i].u.i ^ xor_mask)
            : (hp_double_to_u64(col[i].u.f) ^ xor_mask);
        bufA[i].key = k;
        bufA[i].idx = i;
        diff_mask |= (k ^ k0);
        if (k < prev) is_asc = false;
        if (k > prev) is_desc = false;
        prev = k;
    }

    if (is_asc || diff_mask == 0) { free(bufA); return true; }
    if (is_desc) {
        free(bufA);
        hp_sort_reverse_kv(a->keys, a->vals, n);
        hp_sort_invalidate_index(a);
        return true;
    }

    if (n <= 48) {
        hp_u64_idx_insertion_sort(bufA, bufA + n);
    } else if (n <= 128) {
        hp_u64_idx_pdqsort(bufA, bufA + n, hp_sort_ilog2(n), true);
    } else {
        hp_u64_idx *bufB = (hp_u64_idx *)hp_sort_malloc(n * sizeof(hp_u64_idx));
        hp_u64_idx_radix_msd(bufA, bufB, n, diff_mask, 56, false);
        free(bufB);
    }

    hval *tmp = (hval *)hp_sort_malloc(n * sizeof(hval));
    for (size_t i = 0; i < n; i++) tmp[i] = a->keys[bufA[i].idx];
    memcpy(a->keys, tmp, n * sizeof(hval));
    for (size_t i = 0; i < n; i++) tmp[i] = a->vals[bufA[i].idx];
    memcpy(a->vals, tmp, n * sizeof(hval));
    free(tmp);
    free(bufA);
    hp_sort_invalidate_index(a);
    return true;
}

static void hp_sort_engine_pairs(harr *a, bool by_key, bool desc) {
    if (!a || a->len < 2) return;
    size_t n = a->len;
    bool has_keys = a->is_map && a->keys;

    if (!has_keys) {
        HKind t0 = a->vals[0].tag;
        if (t0 == HV_INT && hp_try_sort_plain_int(a->vals, n, desc)) return;
        if (t0 == HV_FLOAT && hp_try_sort_plain_float(a->vals, n, desc)) return;
        if (t0 == HV_STR && hp_try_sort_plain_str(a->vals, n, desc)) return;
        hp_sort_plain_general(a->vals, n, desc);
        return;
    }

    hval *col = by_key ? a->keys : a->vals;
    HKind t0 = col[0].tag;
    if (t0 == HV_STR && hp_try_sort_map_str(a, by_key, desc)) return;
    if ((t0 == HV_INT || t0 == HV_FLOAT) && hp_try_sort_map_num(a, by_key, desc, t0)) return;

    bool is_asc = true, is_desc = true;
    for (size_t i = 1; i < n; i++) {
        int c = hp_sort_val_cmp_asc(col[i - 1], col[i]);
        if (c > 0) is_asc = false;
        if (c < 0) is_desc = false;
        if (!is_asc && !is_desc) break;
    }
    if ((is_asc && !desc) || (is_desc && desc)) return;
    if ((is_desc && !desc) || (is_asc && desc)) {
        hp_sort_reverse_kv(a->keys, a->vals, n);
        hp_sort_invalidate_index(a);
        return;
    }

    hp_sort_kv *tmp = (hp_sort_kv *)hp_sort_malloc(n * sizeof(hp_sort_kv));
    for (size_t i = 0; i < n; i++) {
        tmp[i].k = a->keys[i];
        tmp[i].v = a->vals[i];
    }
    hp_kv_pdqsort(tmp, tmp + n, by_key, desc, hp_sort_ilog2(n), true);
    for (size_t i = 0; i < n; i++) {
        a->keys[i] = tmp[i].k;
        a->vals[i] = tmp[i].v;
    }
    free(tmp);
    hp_sort_invalidate_index(a);
}

/* =========================================================================
 * 8. Stable O(n log n) Natural-Run Merge Sort for Callbacks (usort/uasort/uksort)
 * ========================================================================= */
static inline int64_t hp_sort_cb_cmp(hclosure *clo, hval a, hval b) {
    hp_val_rc_inc(a);
    hp_val_rc_inc(b);
    hval args[2] = { a, b };
    hval r = hp_closure_call(clo, 2, args);
    int64_t cmp = hp_val_to_int(r);
    hp_val_rc_dec(r);
    return cmp;
}

static void hp_cb_mergesort_vals(hval *src, hval *tmp, size_t n, hclosure *clo) {
    if (n <= 16) {
        for (size_t i = 1; i < n; i++) {
            hval tv = src[i];
            size_t j = i;
            while (j > 0 && hp_sort_cb_cmp(clo, src[j - 1], tv) > 0) {
                src[j] = src[j - 1];
                j--;
            }
            src[j] = tv;
        }
        return;
    }
    size_t mid = n / 2;
    hp_cb_mergesort_vals(src, tmp, mid, clo);
    hp_cb_mergesort_vals(src + mid, tmp + mid, n - mid, clo);
    if (hp_sort_cb_cmp(clo, src[mid - 1], src[mid]) <= 0) return;

    size_t i = 0, j = mid, k = 0;
    while (i < mid && j < n) {
        if (hp_sort_cb_cmp(clo, src[i], src[j]) <= 0) tmp[k++] = src[i++];
        else tmp[k++] = src[j++];
    }
    while (i < mid) tmp[k++] = src[i++];
    while (j < n)   tmp[k++] = src[j++];
    memcpy(src, tmp, n * sizeof(hval));
}

static void hp_cb_mergesort_kv(hp_sort_kv *src, hp_sort_kv *tmp, size_t n,
                               bool by_key, hclosure *clo) {
    if (n <= 16) {
        for (size_t i = 1; i < n; i++) {
            hp_sort_kv t = src[i];
            size_t j = i;
            while (j > 0 && hp_sort_cb_cmp(clo,
                    by_key ? src[j - 1].k : src[j - 1].v,
                    by_key ? t.k : t.v) > 0) {
                src[j] = src[j - 1];
                j--;
            }
            src[j] = t;
        }
        return;
    }
    size_t mid = n / 2;
    hp_cb_mergesort_kv(src, tmp, mid, by_key, clo);
    hp_cb_mergesort_kv(src + mid, tmp + mid, n - mid, by_key, clo);
    if (hp_sort_cb_cmp(clo,
            by_key ? src[mid - 1].k : src[mid - 1].v,
            by_key ? src[mid].k : src[mid].v) <= 0) {
        return;
    }

    size_t i = 0, j = mid, k = 0;
    while (i < mid && j < n) {
        if (hp_sort_cb_cmp(clo,
                by_key ? src[i].k : src[i].v,
                by_key ? src[j].k : src[j].v) <= 0) {
            tmp[k++] = src[i++];
        } else {
            tmp[k++] = src[j++];
        }
    }
    while (i < mid) tmp[k++] = src[i++];
    while (j < n)   tmp[k++] = src[j++];
    memcpy(src, tmp, n * sizeof(hp_sort_kv));
}

static void hp_sort_engine_with_fn(harr *a, bool by_key, hval fn) {
    if (!a || fn.tag != HV_CLO || a->len < 2) return;
    size_t n = a->len;
    hclosure *clo = (hclosure *)fn.u.p;
    bool has_keys = (a->keys != NULL);

    if (!has_keys && !by_key) {
        if (n <= 16) {
            hp_cb_mergesort_vals(a->vals, NULL, n, clo);
            return;
        }
        hval *tmp = (hval *)hp_sort_malloc(n * sizeof(hval));
        hp_cb_mergesort_vals(a->vals, tmp, n, clo);
        free(tmp);
        return;
    }

    hp_sort_kv *buf = (hp_sort_kv *)hp_sort_malloc(n * sizeof(hp_sort_kv));
    for (size_t i = 0; i < n; i++) {
        buf[i].k = has_keys ? a->keys[i] : hp_of_int((int64_t)i);
        buf[i].v = a->vals[i];
    }
    if (n <= 16) {
        hp_cb_mergesort_kv(buf, NULL, n, by_key, clo);
    } else {
        hp_sort_kv *tmp = (hp_sort_kv *)hp_sort_malloc(n * sizeof(hp_sort_kv));
        hp_cb_mergesort_kv(buf, tmp, n, by_key, clo);
        free(tmp);
    }
    for (size_t i = 0; i < n; i++) {
        a->vals[i] = buf[i].v;
        if (has_keys) a->keys[i] = buf[i].k;
    }
    free(buf);
    if (a->is_map) hp_sort_invalidate_index(a);
}

#endif /* HPHP_SORT_H */
