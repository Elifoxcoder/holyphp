/* hphp_abi.c — non-inline C ABI shims for the native x86-64 HolyPHP backend.
 *
 * The C backend relies on `static inline` helpers in hphp_rt.h and GCC's
 * libgcc (__divti3 / __modti3 for 128-bit division). The native x86-64
 * backend links directly with /usr/bin/ld against precompiled static
 * runtime archives (zero GCC, zero libgcc). This file exports clean C ABI
 * entry points for helpers that are either cold/complex or need pure-C
 * implementations without libgcc.
 */
#if !defined(_WIN32)
#define _GNU_SOURCE 1
#define _DEFAULT_SOURCE 1
#endif

#include "hphp_rt.h"
#include <stdlib.h>

/* Hidden __dso_handle required by glibc's libc_nonshared.a(atexit.oS) when
 * linking directly with /usr/bin/ld without GCC's crtbegin.o. */
#if !defined(_WIN32)
void *__dso_handle __attribute__((visibility("hidden"))) = (void *)0;
#endif

/* ---------------- 128-bit division / modulo (no libgcc) ---------------- */

static hp_u128 hp_u128_divmod(hp_u128 n, hp_u128 d, hp_u128 *rem_out) {
    /* Fast path when both operands fit in 64 bits. */
    if ((n >> 64) == 0 && (d >> 64) == 0) {
        uint64_t n64 = (uint64_t)n;
        uint64_t d64 = (uint64_t)d;
        if (rem_out) *rem_out = (hp_u128)(n64 % d64);
        return (hp_u128)(n64 / d64);
    }
    hp_u128 q = 0;
    hp_u128 r = 0;
    for (int bit = 127; bit >= 0; bit--) {
        r = (r << 1) | ((n >> bit) & (hp_u128)1);
        if (r >= d) {
            r -= d;
            q |= ((hp_u128)1 << bit);
        }
    }
    if (rem_out) *rem_out = r;
    return q;
}

hp_i128 hp_i128_div_rt(hp_i128 a, hp_i128 b) {
    if (b == 0) hp_throw_str("Division by zero");
    hp_i128 min_val = (hp_i128)((hp_u128)1 << 127);
    if (a == min_val && b == -1) return min_val;
    bool neg_a = a < 0;
    bool neg_b = b < 0;
    hp_u128 ua = neg_a ? ((hp_u128)0 - (hp_u128)a) : (hp_u128)a;
    hp_u128 ub = neg_b ? ((hp_u128)0 - (hp_u128)b) : (hp_u128)b;
    hp_u128 uq = hp_u128_divmod(ua, ub, NULL);
    return (neg_a != neg_b) ? (hp_i128)((hp_u128)0 - uq) : (hp_i128)uq;
}

hp_i128 hp_i128_mod_rt(hp_i128 a, hp_i128 b) {
    if (b == 0) hp_throw_str("Modulo by zero");
    hp_i128 min_val = (hp_i128)((hp_u128)1 << 127);
    if (a == min_val && b == -1) return 0;
    bool neg_a = a < 0;
    bool neg_b = b < 0;
    hp_u128 ua = neg_a ? ((hp_u128)0 - (hp_u128)a) : (hp_u128)a;
    hp_u128 ub = neg_b ? ((hp_u128)0 - (hp_u128)b) : (hp_u128)b;
    hp_u128 ur = 0;
    (void)hp_u128_divmod(ua, ub, &ur);
    return neg_a ? (hp_i128)((hp_u128)0 - ur) : (hp_i128)ur;
}

/* ---------------- TLS cleanup scope shims ---------------- */

void *hp_cleanup_mark_rt(void) {
    return (void *)(uintptr_t)hp_cleanup_len;
}

void hp_cleanup_pop_to_rt(void *mark) {
    if ((size_t)(uintptr_t)mark != hp_cleanup_len) {
        hp_cleanup_pop_to_slow(mark);
    }
}

/* ---------------- scalar & boxing shims ---------------- */

int64_t hp_val_to_int_rt(hval v) {
    return v.tag == HV_INT ? v.u.i : hp_val_to_int_slow(v);
}

int64_t hp_mod_i_rt(int64_t a, int64_t b) {
    if (b == 0) hp_throw_str("Modulo by zero");
    if (a == INT64_MIN && b == -1) return 0;
    return a % b;
}

int64_t hp_div_i_rt(int64_t a, int64_t b) {
    if (b == 0) hp_throw_str("Division by zero");
    if (a == INT64_MIN && b == -1) return INT64_MIN;
    return a / b;
}

double hp_div_f_rt(double a, double b) {
    if (b == 0.0) hp_throw_str("Division by zero");
    return a / b;
}

hval hp_of_int_rt(int64_t i)   { return hp_of_int(i); }
hval hp_of_float_rt(double f)  { return hp_of_float(f); }
hval hp_of_bool_rt(bool b)     { return hp_of_bool(b); }
hval hp_of_str_rt(hstr *s)     { return hp_of_str(s); }
hval hp_of_arr_rt(harr *a)     { return hp_of_arr(a); }
hval hp_of_ptr_rt(void *p)     { return hp_of_ptr(p); }

/* ---------------- object / literal / srcloc shims ---------------- */

void hp_object_init_rt(hobj *obj,
                       hp_drop_fn drop,
                       void (*trace)(void *),
                       void (*clear)(void *),
                       void (*destroy)(void *)) {
    obj->rc = 1;
    obj->drop = drop;
    obj->trace = trace;
    obj->gc = NULL;
    obj->weak_refs = NULL;
    hp_gc_register(obj, &obj->rc, &obj->gc, trace, clear, destroy);
}

void hp_free_rt(void *p) {
    free(p);
}

hstr *hp_str_lit_site_rt(_Atomic(hstr *) *slot, const char *cstr) {
    return hp_str_lit_site(slot, cstr);
}

void hp_set_srcloc_table_rt(const hp_srcloc *table, int count) {
    hp_loc_table = table;
    hp_loc_count = count;
}

void hp_set_loc_rt(int loc) {
    hp_loc = loc;
}

/* ---------------- argv superglobal storage for native programs ---------------- */
/* Generated main() stores argc/argv via hp_native_init_args() or directly into
 * module-local globals; exposing helpers avoids symbol clashes. */
static int hp_native_argc_val = 0;
static harr *hp_native_argv_val = NULL;

void hp_native_init_args(int argc, char **argv) {
    hp_native_argc_val = argc;
    hp_native_argv_val = hp_argv_from_c(argc, argv);
}

int64_t hp_native_get_argc(void) {
    return (int64_t)hp_native_argc_val;
}

harr *hp_native_get_argv(void) {
    return hp_native_argv_val;
}
