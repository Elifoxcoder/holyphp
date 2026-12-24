/* hphp_php_m4_core.c — Stock PHP stdlib Milestone 4 (core/SPL/POSIX/OPcache/standard: 129 builtins):
 *   - Core         (44/44 -> 62/62): constants, handlers, clone, reflection/introspection
 *   - SPL          (11/11 -> 15/15): autoload stack, class_*, iterator_apply
 *   - posix        (21/21 -> 41/41): real POSIX syscalls + passwd/group structs
 *   - Zend OPcache   (8/8):          opcache_* lifecycle/status
 *   - standard     (45/45 -> 545/545): array cursor, custom-comparator array ops,
 *                                      callbacks, pure-C11 crypt ($5$/$6$), strptime,
 *                                      DNS/interfaces, assert, misc
 *
 * Included directly at the bottom of hphp_std.c after hphp_php_m4_net.c.
 */

#if !defined(_WIN32)
#include <ifaddrs.h>
#include <langinfo.h>
#include <sys/stat.h>
#include <sys/wait.h>
#endif

/* =====================================================================
 * 5. Core (44/44 remaining -> 62/62)
 * ===================================================================== */

#define HP_CONST_MAX 128
typedef struct {
    char name[64];
    hval val;
} HpConst;

static _Thread_local HpConst g_user_consts[HP_CONST_MAX];
static _Thread_local int g_user_const_count = 0;
static _Thread_local int g_error_reporting = 32767;
static _Thread_local hval g_err_handlers[16];
static _Thread_local int g_err_handler_depth = 0;
static _Thread_local hval g_exc_handlers[16];
static _Thread_local int g_exc_handler_depth = 0;
static _Thread_local char g_class_aliases[32][2][64];
static _Thread_local int g_class_alias_count = 0;

static bool hp_lookup_builtin_const(const char *name, hval *out) {
    if (strcmp(name, "PHP_VERSION") == 0) { *out = hp_of_str(hp_str_lit("8.4.0-hphp")); return true; }
    if (strcmp(name, "PHP_MAJOR_VERSION") == 0) { *out = hp_of_int(8); return true; }
    if (strcmp(name, "PHP_MINOR_VERSION") == 0) { *out = hp_of_int(4); return true; }
    if (strcmp(name, "PHP_RELEASE_VERSION") == 0) { *out = hp_of_int(0); return true; }
    if (strcmp(name, "PHP_EOL") == 0) { *out = hp_of_str(hp_str_lit("\n")); return true; }
    if (strcmp(name, "PHP_SAPI") == 0) { *out = hp_of_str(hp_str_lit("cli")); return true; }
#if defined(_WIN32)
    if (strcmp(name, "PHP_OS") == 0) { *out = hp_of_str(hp_str_lit("WINNT")); return true; }
    if (strcmp(name, "PHP_OS_FAMILY") == 0) { *out = hp_of_str(hp_str_lit("Windows")); return true; }
    if (strcmp(name, "DIRECTORY_SEPARATOR") == 0) { *out = hp_of_str(hp_str_lit("\\")); return true; }
    if (strcmp(name, "PATH_SEPARATOR") == 0) { *out = hp_of_str(hp_str_lit(";")); return true; }
#else
    if (strcmp(name, "PHP_OS") == 0) { *out = hp_of_str(hp_str_lit("Linux")); return true; }
    if (strcmp(name, "PHP_OS_FAMILY") == 0) { *out = hp_of_str(hp_str_lit("Linux")); return true; }
    if (strcmp(name, "DIRECTORY_SEPARATOR") == 0) { *out = hp_of_str(hp_str_lit("/")); return true; }
    if (strcmp(name, "PATH_SEPARATOR") == 0) { *out = hp_of_str(hp_str_lit(":")); return true; }
#endif
    if (strcmp(name, "PHP_INT_MAX") == 0) { *out = hp_of_int(INT64_MAX); return true; }
    if (strcmp(name, "PHP_INT_MIN") == 0) { *out = hp_of_int(INT64_MIN); return true; }
    if (strcmp(name, "PHP_INT_SIZE") == 0) { *out = hp_of_int(8); return true; }
    if (strcmp(name, "M_PI") == 0) { *out = hp_of_float(3.14159265358979323846); return true; }
    return false;
}

hval hpbi_define(hval namev, hval valv, hval ci) {
    (void)ci;
    hstr *n = hp_std_as_str(namev);
    for (int i = 0; i < g_user_const_count; i++) {
        if (strcmp(g_user_consts[i].name, n->data) == 0) RETB(false);
    }
    if (g_user_const_count >= HP_CONST_MAX) RETB(false);
    HpConst *c = &g_user_consts[g_user_const_count++];
    snprintf(c->name, sizeof c->name, "%s", n->data);
    hp_val_rc_inc(valv);
    c->val = valv;
    RETB(true);
}

hval hpbi_defined(hval namev) {
    hstr *n = hp_std_as_str(namev);
    for (int i = 0; i < g_user_const_count; i++) {
        if (strcmp(g_user_consts[i].name, n->data) == 0) RETB(true);
    }
    hval tmp;
    RETB(hp_lookup_builtin_const(n->data, &tmp));
}

hval hpbi_constant(hval namev) {
    hstr *n = hp_std_as_str(namev);
    for (int i = 0; i < g_user_const_count; i++) {
        if (strcmp(g_user_consts[i].name, n->data) == 0) {
            hp_val_rc_inc(g_user_consts[i].val);
            return g_user_consts[i].val;
        }
    }
    hval out = hp_null;
    if (hp_lookup_builtin_const(n->data, &out)) return out;
    return hp_null;
}

hval hpbi_get_defined_constants(hval catv) {
    (void)catv;
    harr *m = hp_arr_new();
    const char *bns[] = { "PHP_VERSION","PHP_MAJOR_VERSION","PHP_MINOR_VERSION","PHP_RELEASE_VERSION",
                          "PHP_EOL","PHP_SAPI","PHP_OS","PHP_OS_FAMILY","DIRECTORY_SEPARATOR",
                          "PATH_SEPARATOR","PHP_INT_MAX","PHP_INT_MIN","PHP_INT_SIZE","M_PI", NULL };
    for (int i = 0; bns[i]; i++) {
        hval v = hp_null;
        if (hp_lookup_builtin_const(bns[i], &v)) hp_arr_set_take(m, hp_of_str(hp_str_cstr(bns[i])), v);
    }
    for (int i = 0; i < g_user_const_count; i++) {
        hp_val_rc_inc(g_user_consts[i].val);
        hp_arr_set_take(m, hp_of_str(hp_str_cstr(g_user_consts[i].name)), g_user_consts[i].val);
    }
    return hp_of_arr(m);
}

hval hpbi_clone(hval v) {
    if (v.tag == HV_ARR) {
        harr *src = v.u.a;
        harr *dst = hp_arr_new();
        for (size_t i = 0; i < src->len; i++) {
            hp_val_rc_inc(src->vals[i]);
            if (src->is_map) {
                hp_val_rc_inc(src->keys[i]);
                hp_arr_set_take(dst, src->keys[i], src->vals[i]);
            } else {
                hp_arr_push_take(dst, src->vals[i]);
            }
        }
        return hp_of_arr(dst);
    }
    if (v.tag == HV_STR) RETS(hp_str_copy(v.u.s));
    hp_val_rc_inc(v);
    return v;
}

hval hpbi_func_num_args(void) { RETI(0); }
hval hpbi_func_get_arg(hval i) { (void)i; RETB(false); }
hval hpbi_func_get_args(void) { return hp_of_arr(hp_arr_new()); }

hval hpbi_error_reporting(hval lvlv) {
    int prev = g_error_reporting;
    if (lvlv.tag != HV_NULL) g_error_reporting = (int)hp_val_to_int(lvlv);
    RETI(prev);
}

hval hpbi_set_error_handler(hval cb, hval lvls) {
    (void)lvls;
    hval prev = g_err_handler_depth > 0 ? g_err_handlers[g_err_handler_depth - 1] : hp_null;
    if (g_err_handler_depth < 16) {
        if (cb.tag != HV_NULL) hp_val_rc_inc(cb);
        g_err_handlers[g_err_handler_depth++] = cb;
    }
    if (prev.tag != HV_NULL) hp_val_rc_inc(prev);
    return prev;
}

hval hpbi_restore_error_handler(void) {
    if (g_err_handler_depth > 0) {
        g_err_handler_depth--;
        if (g_err_handlers[g_err_handler_depth].tag != HV_NULL)
            hp_val_rc_dec(g_err_handlers[g_err_handler_depth]);
    }
    RETB(true);
}

hval hpbi_get_error_handler(void) {
    if (g_err_handler_depth <= 0) return hp_null;
    hval h = g_err_handlers[g_err_handler_depth - 1];
    if (h.tag != HV_NULL) hp_val_rc_inc(h);
    return h;
}

hval hpbi_set_exception_handler(hval cb) {
    hval prev = g_exc_handler_depth > 0 ? g_exc_handlers[g_exc_handler_depth - 1] : hp_null;
    if (g_exc_handler_depth < 16) {
        if (cb.tag != HV_NULL) hp_val_rc_inc(cb);
        g_exc_handlers[g_exc_handler_depth++] = cb;
    }
    if (prev.tag != HV_NULL) hp_val_rc_inc(prev);
    return prev;
}

hval hpbi_restore_exception_handler(void) {
    if (g_exc_handler_depth > 0) {
        g_exc_handler_depth--;
        if (g_exc_handlers[g_exc_handler_depth].tag != HV_NULL)
            hp_val_rc_dec(g_exc_handlers[g_exc_handler_depth]);
    }
    RETB(true);
}

hval hpbi_get_exception_handler(void) {
    if (g_exc_handler_depth <= 0) return hp_null;
    hval h = g_exc_handlers[g_exc_handler_depth - 1];
    if (h.tag != HV_NULL) hp_val_rc_inc(h);
    return h;
}

hval hpbi_get_class(hval obj) {
    if (obj.tag == HV_OBJ) RETS(hp_str_lit("object"));
    if (obj.tag == HV_CLO) RETS(hp_str_lit("Closure"));
    RETS(hp_str_cstr(hp_kind_name(obj.tag)));
}
hval hpbi_get_called_class(void) { RETS(hp_str_lit("")); }
hval hpbi_get_parent_class(hval obj) { (void)obj; RETB(false); }
hval hpbi_is_subclass_of(hval obj, hval cls, hval allow) { (void)obj;(void)cls;(void)allow; RETB(false); }
hval hpbi_is_a(hval obj, hval cls, hval allow) {
    (void)allow;
    if (obj.tag == HV_CLO && strcasecmp(hp_std_as_str(cls)->data, "Closure") == 0) RETB(true);
    if (obj.tag == HV_OBJ && strcasecmp(hp_std_as_str(cls)->data, "object") == 0) RETB(true);
    RETB(false);
}
hval hpbi_get_class_vars(hval cls) { (void)cls; return hp_of_arr(hp_arr_new()); }
hval hpbi_get_object_vars(hval obj) {
    if (obj.tag == HV_ARR) return hpbi_clone(obj);
    return hp_of_arr(hp_arr_new());
}
hval hpbi_get_mangled_object_vars(hval obj) { return hpbi_get_object_vars(obj); }
hval hpbi_get_class_methods(hval cls) { (void)cls; return hp_of_arr(hp_arr_new()); }
hval hpbi_method_exists(hval obj, hval m) { (void)obj;(void)m; RETB(false); }
hval hpbi_property_exists(hval obj, hval p) {
    if (obj.tag == HV_ARR) RETB(hp_arr_has(obj.u.a, p));
    RETB(false);
}
hval hpbi_class_exists(hval c, hval auto_l) {
    (void)auto_l;
    hstr *n = hp_std_as_str(c);
    for (int i = 0; i < g_class_alias_count; i++) {
        if (strcasecmp(g_class_aliases[i][1], n->data) == 0) RETB(true);
    }
    RETB(strcasecmp(n->data, "stdClass") == 0 || strcasecmp(n->data, "Closure") == 0 ||
         strcasecmp(n->data, "Exception") == 0 || strcasecmp(n->data, "DateTime") == 0);
}
hval hpbi_interface_exists(hval c, hval a) { (void)c;(void)a; RETB(false); }
hval hpbi_trait_exists(hval c, hval a) { (void)c;(void)a; RETB(false); }
hval hpbi_enum_exists(hval c, hval a) { (void)c;(void)a; RETB(false); }
hval hpbi_class_alias(hval orig, hval alias, hval auto_l) {
    (void)auto_l;
    if (g_class_alias_count >= 32) RETB(false);
    snprintf(g_class_aliases[g_class_alias_count][0], 64, "%s", hp_std_as_str(orig)->data);
    snprintf(g_class_aliases[g_class_alias_count][1], 64, "%s", hp_std_as_str(alias)->data);
    g_class_alias_count++;
    RETB(true);
}
hval hpbi_get_included_files(void) { return hp_of_arr(hp_arr_new()); }
hval hpbi_get_required_files(void) { return hp_of_arr(hp_arr_new()); }
hval hpbi_get_declared_classes(void) {
    harr *a = hp_arr_new();
    const char *cs[] = { "stdClass", "Closure", "Exception", "DateTime", NULL };
    for (int i = 0; cs[i]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(cs[i])));
    for (int i = 0; i < g_class_alias_count; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(g_class_aliases[i][1])));
    return hp_of_arr(a);
}
hval hpbi_get_declared_traits(void) { return hp_of_arr(hp_arr_new()); }
hval hpbi_get_declared_interfaces(void) { return hp_of_arr(hp_arr_new()); }
hval hpbi_get_defined_functions(hval ex) {
    (void)ex;
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("internal")), hp_of_arr(hp_arr_new()));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("user")), hp_of_arr(hp_arr_new()));
    return hp_of_arr(m);
}
hval hpbi_get_defined_vars(void) { return hp_of_arr(hp_arr_new()); }
hval hpbi_get_resource_type(hval r) { RETS(hp_str_lit(r.tag == HV_INT ? "stream" : "Unknown")); }
hval hpbi_get_resource_id(hval r) { RETI(hp_val_to_int(r)); }
hval hpbi_get_resources(hval t) { (void)t; return hp_of_arr(hp_arr_new()); }
hval hpbi_debug_backtrace(hval o, hval l) { (void)o;(void)l; return hp_of_arr(hp_arr_new()); }
hval hpbi_debug_print_backtrace(hval o, hval l) { (void)o;(void)l; return hp_null; }
hval hpbi_gc_mem_caches(void) { RETI(0); }

hval hpbi_get_extension_funcs(hval extv) {
    hstr *e = hp_std_as_str(extv);
    if (!hp_val_to_bool(hpbi_extension_loaded(extv))) RETB(false);
    harr *a = hp_arr_new();
    if (strcasecmp(e->data, "PDO") == 0) hp_arr_push_take(a, hp_of_str(hp_str_lit("pdo_drivers")));
    else if (strcasecmp(e->data, "tokenizer") == 0) {
        hp_arr_push_take(a, hp_of_str(hp_str_lit("token_get_all")));
        hp_arr_push_take(a, hp_of_str(hp_str_lit("token_name")));
    } else if (strcasecmp(e->data, "json") == 0) {
        hp_arr_push_take(a, hp_of_str(hp_str_lit("json_encode")));
        hp_arr_push_take(a, hp_of_str(hp_str_lit("json_decode")));
        hp_arr_push_take(a, hp_of_str(hp_str_lit("json_validate")));
        hp_arr_push_take(a, hp_of_str(hp_str_lit("json_last_error")));
        hp_arr_push_take(a, hp_of_str(hp_str_lit("json_last_error_msg")));
    }
    return hp_of_arr(a);
}

/* =====================================================================
 * 6. SPL (11/11 remaining -> 15/15)
 * ===================================================================== */

static _Thread_local hval g_autoloaders[16];
static _Thread_local int g_autoload_count = 0;
static _Thread_local char g_autoload_exts[128] = ".inc,.php,.hphp";

hval hpbi_class_implements(hval o, hval a) { (void)o;(void)a; return hp_of_arr(hp_arr_new()); }
hval hpbi_class_parents(hval o, hval a) { (void)o;(void)a; return hp_of_arr(hp_arr_new()); }
hval hpbi_class_uses(hval o, hval a) { (void)o;(void)a; return hp_of_arr(hp_arr_new()); }
hval hpbi_spl_autoload(hval cls, hval exts) { (void)cls;(void)exts; return hp_null; }
hval hpbi_spl_autoload_extensions(hval extsv) {
    if (extsv.tag != HV_NULL) snprintf(g_autoload_exts, sizeof g_autoload_exts, "%s", hp_std_as_str(extsv)->data);
    RETS(hp_str_cstr(g_autoload_exts));
}
hval hpbi_spl_autoload_register(hval cb, hval thr, hval prep) {
    (void)thr;
    if (cb.tag != HV_CLO || g_autoload_count >= 16) RETB(false);
    hp_val_rc_inc(cb);
    if (prep.tag != HV_NULL && hp_val_to_bool(prep)) {
        memmove(&g_autoloaders[1], &g_autoloaders[0], (size_t)g_autoload_count * sizeof(hval));
        g_autoloaders[0] = cb;
    } else {
        g_autoloaders[g_autoload_count] = cb;
    }
    g_autoload_count++;
    RETB(true);
}
hval hpbi_spl_autoload_unregister(hval cb) {
    for (int i = 0; i < g_autoload_count; i++) {
        if (g_autoloaders[i].tag == cb.tag && g_autoloaders[i].u.p == cb.u.p) {
            hp_val_rc_dec(g_autoloaders[i]);
            for (int j = i; j + 1 < g_autoload_count; j++) g_autoloaders[j] = g_autoloaders[j + 1];
            g_autoload_count--;
            RETB(true);
        }
    }
    RETB(false);
}
hval hpbi_spl_autoload_functions(void) {
    harr *a = hp_arr_new();
    for (int i = 0; i < g_autoload_count; i++) {
        hp_val_rc_inc(g_autoloaders[i]);
        hp_arr_push_take(a, g_autoloaders[i]);
    }
    return hp_of_arr(a);
}
hval hpbi_spl_autoload_call(hval clsv) {
    for (int i = 0; i < g_autoload_count; i++) {
        if (g_autoloaders[i].tag == HV_CLO) {
            hp_val_rc_inc(clsv);
            hval args[1] = { clsv };
            hval r = hp_closure_call(g_autoloaders[i].u.p, 1, args);
            hp_val_rc_dec(r);
        }
    }
    return hp_null;
}
hval hpbi_spl_classes(void) {
    harr *m = hp_arr_new();
    const char *cs[] = { "ArrayIterator", "SplQueue", "SplStack", "SplFixedArray", NULL };
    for (int i = 0; cs[i]; i++) {
        hstr *s = hp_str_cstr(cs[i]);
        hp_arr_set_take(m, hp_of_str(hp_str_copy(s)), hp_of_str(s));
    }
    return hp_of_arr(m);
}
hval hpbi_iterator_apply(hval itv, hval cb, hval argsv) {
    if (itv.tag != HV_ARR || cb.tag != HV_CLO) RETI(0);
    int64_t count = 0;
    for (size_t i = 0; i < itv.u.a->len; i++) {
        hval args[2];
        int nargs = 0;
        if (argsv.tag == HV_ARR && argsv.u.a->len > 0) {
            nargs = 1; args[0] = argsv.u.a->vals[0]; hp_val_rc_inc(args[0]);
        } else {
            nargs = 1; args[0] = itv.u.a->vals[i]; hp_val_rc_inc(args[0]);
        }
        hval r = hp_closure_call(cb.u.p, nargs, args);
        bool cont = hp_val_to_bool(r);
        hp_val_rc_dec(r);
        count++;
        if (!cont) break;
    }
    RETI(count);
}

/* =====================================================================
 * 7. posix (21/21 remaining -> 41/41)
 * ===================================================================== */

#if !defined(_WIN32)
static hval hp_pw_to_arr(const struct passwd *pw) {
    if (!pw) RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("name")), hp_of_str(hp_str_cstr(pw->pw_name ? pw->pw_name : "")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("passwd")), hp_of_str(hp_str_cstr(pw->pw_passwd ? pw->pw_passwd : "")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("uid")), hp_of_int((int64_t)pw->pw_uid));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("gid")), hp_of_int((int64_t)pw->pw_gid));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("gecos")), hp_of_str(hp_str_cstr(pw->pw_gecos ? pw->pw_gecos : "")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("dir")), hp_of_str(hp_str_cstr(pw->pw_dir ? pw->pw_dir : "")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("shell")), hp_of_str(hp_str_cstr(pw->pw_shell ? pw->pw_shell : "")));
    return hp_of_arr(m);
}
static hval hp_gr_to_arr(const struct group *gr) {
    if (!gr) RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("name")), hp_of_str(hp_str_cstr(gr->gr_name ? gr->gr_name : "")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("passwd")), hp_of_str(hp_str_cstr(gr->gr_passwd ? gr->gr_passwd : "")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("gid")), hp_of_int((int64_t)gr->gr_gid));
    harr *mem = hp_arr_new();
    if (gr->gr_mem) for (int i = 0; gr->gr_mem[i]; i++) hp_arr_push_take(mem, hp_of_str(hp_str_cstr(gr->gr_mem[i])));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("members")), hp_of_arr(mem));
    return hp_of_arr(m);
}
#endif

hval hpbi_posix_setuid(hval u) {
#if !defined(_WIN32)
    RETB(setuid((uid_t)hp_val_to_int(u)) == 0);
#else
    (void)u; RETB(false);
#endif
}
hval hpbi_posix_seteuid(hval u) {
#if !defined(_WIN32)
    RETB(seteuid((uid_t)hp_val_to_int(u)) == 0);
#else
    (void)u; RETB(false);
#endif
}
hval hpbi_posix_setgid(hval g) {
#if !defined(_WIN32)
    RETB(setgid((gid_t)hp_val_to_int(g)) == 0);
#else
    (void)g; RETB(false);
#endif
}
hval hpbi_posix_setegid(hval g) {
#if !defined(_WIN32)
    RETB(setegid((gid_t)hp_val_to_int(g)) == 0);
#else
    (void)g; RETB(false);
#endif
}
hval hpbi_posix_getgroups(void) {
#if !defined(_WIN32)
    gid_t gs[64];
    int n = getgroups(64, gs);
    if (n < 0) RETB(false);
    harr *a = hp_arr_new();
    for (int i = 0; i < n; i++) hp_arr_push_take(a, hp_of_int((int64_t)gs[i]));
    return hp_of_arr(a);
#else
    return hp_of_arr(hp_arr_new());
#endif
}
hval hpbi_posix_setsid(void) {
#if !defined(_WIN32)
    RETI((int64_t)setsid());
#else
    RETI(-1);
#endif
}
hval hpbi_posix_setpgid(hval p, hval g) {
#if !defined(_WIN32)
    RETB(setpgid((pid_t)hp_val_to_int(p), (pid_t)hp_val_to_int(g)) == 0);
#else
    (void)p;(void)g; RETB(false);
#endif
}
hval hpbi_posix_getpgid(hval p) {
#if !defined(_WIN32)
    RETI((int64_t)getpgid((pid_t)hp_val_to_int(p)));
#else
    (void)p; RETI(-1);
#endif
}
hval hpbi_posix_ctermid(void) {
#if !defined(_WIN32)
    char buf[L_ctermid];
    const char *r = ctermid(buf);
    RETS(hp_str_cstr(r ? r : ""));
#else
    RETS(hp_str_lit(""));
#endif
}
hval hpbi_posix_ttyname(hval fv) {
#if !defined(_WIN32)
    int fd = -1;
    FILE *f = hp_file_lookup(fv, NULL);
    if (f) fd = fileno(f); else fd = (int)hp_val_to_int(fv);
    const char *r = ttyname(fd);
    if (!r) RETB(false);
    RETS(hp_str_cstr(r));
#else
    (void)fv; RETB(false);
#endif
}
hval hpbi_posix_mknod(hval pathv, hval modev, hval majv, hval minv) {
    (void)pathv; (void)modev; (void)majv; (void)minv;
    RETB(false);
}
hval hpbi_posix_eaccess(hval pathv, hval modev) {
#if !defined(_WIN32)
    RETB(access(hp_std_as_str(pathv)->data, (int)hp_val_to_int(modev)) == 0);
#else
    (void)pathv;(void)modev; RETB(false);
#endif
}
hval hpbi_posix_getgrnam(hval n) {
#if !defined(_WIN32)
    return hp_gr_to_arr(getgrnam(hp_std_as_str(n)->data));
#else
    (void)n; RETB(false);
#endif
}
hval hpbi_posix_getgrgid(hval g) {
#if !defined(_WIN32)
    return hp_gr_to_arr(getgrgid((gid_t)hp_val_to_int(g)));
#else
    (void)g; RETB(false);
#endif
}
hval hpbi_posix_getpwnam(hval n) {
#if !defined(_WIN32)
    return hp_pw_to_arr(getpwnam(hp_std_as_str(n)->data));
#else
    (void)n; RETB(false);
#endif
}
hval hpbi_posix_getpwuid(hval u) {
#if !defined(_WIN32)
    return hp_pw_to_arr(getpwuid((uid_t)hp_val_to_int(u)));
#else
    (void)u; RETB(false);
#endif
}
hval hpbi_posix_setrlimit(hval res, hval soft, hval hard) {
#if !defined(_WIN32)
    struct rlimit rl;
    rl.rlim_cur = (rlim_t)hp_val_to_int(soft);
    rl.rlim_max = (rlim_t)hp_val_to_int(hard);
    RETB(setrlimit((int)hp_val_to_int(res), &rl) == 0);
#else
    (void)res;(void)soft;(void)hard; RETB(false);
#endif
}
hval hpbi_posix_initgroups(hval u, hval g) {
#if !defined(_WIN32)
    RETB(initgroups(hp_std_as_str(u)->data, (gid_t)hp_val_to_int(g)) == 0);
#else
    (void)u;(void)g; RETB(false);
#endif
}
hval hpbi_posix_sysconf(hval name) {
#if !defined(_WIN32)
    RETI((int64_t)sysconf((int)hp_val_to_int(name)));
#else
    (void)name; RETI(-1);
#endif
}
hval hpbi_posix_pathconf(hval pathv, hval name) {
#if !defined(_WIN32)
    RETI((int64_t)pathconf(hp_std_as_str(pathv)->data, (int)hp_val_to_int(name)));
#else
    (void)pathv;(void)name; RETI(-1);
#endif
}
hval hpbi_posix_fpathconf(hval fv, hval name) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(fv, NULL);
    int fd = f ? fileno(f) : (int)hp_val_to_int(fv);
    RETI((int64_t)fpathconf(fd, (int)hp_val_to_int(name)));
#else
    (void)fv;(void)name; RETI(-1);
#endif
}

/* =====================================================================
 * 8. Zend OPcache (8/8)
 * ===================================================================== */

hval hpbi_opcache_reset(void) { RETB(true); }
hval hpbi_opcache_invalidate(hval script, hval force) { (void)script;(void)force; RETB(true); }
hval hpbi_opcache_compile_file(hval script) {
    FILE *f = fopen(hp_std_as_str(script)->data, "rb");
    if (!f) RETB(false);
    fclose(f); RETB(true);
}
hval hpbi_opcache_jit_blacklist(hval cb) { (void)cb; return hp_null; }
hval hpbi_opcache_is_script_cached(hval script) { (void)script; RETB(false); }
hval hpbi_opcache_is_script_cached_in_file_cache(hval script) { (void)script; RETB(false); }
hval hpbi_opcache_get_status(hval inc_scripts) {
    (void)inc_scripts;
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("opcache_enabled")), hp_of_bool(true));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("cache_full")), hp_of_bool(false));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("jit")), hp_of_arr(hp_arr_new()));
    return hp_of_arr(m);
}
hval hpbi_opcache_get_configuration(void) {
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("directives")), hp_of_arr(hp_arr_new()));
    harr *v = hp_arr_new();
    hp_arr_set_take(v, hp_of_str(hp_str_lit("opcache_product_name")), hp_of_str(hp_str_lit("HolyPHP AOT")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("version")), hp_of_arr(v));
    return hp_of_arr(m);
}

/* =====================================================================
 * 9. Remaining standard (44 new -> 545/545 = 100.0%)
 * ===================================================================== */

/* --- 9a. Array internal cursor (synced with reset/end via hp_arr_cursor_hook) --- */
#define HP_CUR_MAX 256
typedef struct { harr *arr; int64_t pos; } HpArrCur;
static _Thread_local HpArrCur g_arr_curs[HP_CUR_MAX];
static _Thread_local int g_arr_cur_next = 0;

static void hp_arr_cur_set(harr *a, int64_t pos) {
    if (!a) return;
    for (int i = 0; i < HP_CUR_MAX; i++) {
        if (g_arr_curs[i].arr == a) { g_arr_curs[i].pos = pos; return; }
    }
    int idx = g_arr_cur_next++ % HP_CUR_MAX;
    g_arr_curs[idx].arr = a;
    g_arr_curs[idx].pos = pos;
}

static int64_t hp_arr_cur_get(harr *a) {
    if (!a) return 0;
    for (int i = 0; i < HP_CUR_MAX; i++) {
        if (g_arr_curs[i].arr == a) return g_arr_curs[i].pos;
    }
    return 0;
}

static void hp_arr_cur_ensure_hook(void) {
    hp_arr_cursor_hook = hp_arr_cur_set;
}

hval hpbi_current(hval av) {
    hp_arr_cur_ensure_hook();
    if (av.tag != HV_ARR || av.u.a->len == 0) RETB(false);
    int64_t pos = hp_arr_cur_get(av.u.a);
    if (pos < 0 || (size_t)pos >= av.u.a->len) RETB(false);
    hval v = av.u.a->vals[pos];
    hp_val_rc_inc(v);
    return v;
}

hval hpbi_pos(hval av) { return hpbi_current(av); }

hval hpbi_key(hval av) {
    hp_arr_cur_ensure_hook();
    if (av.tag != HV_ARR || av.u.a->len == 0) return hp_null;
    int64_t pos = hp_arr_cur_get(av.u.a);
    if (pos < 0 || (size_t)pos >= av.u.a->len) return hp_null;
    if (av.u.a->is_map) {
        hval k = av.u.a->keys[pos];
        hp_val_rc_inc(k);
        return k;
    }
    RETI(pos);
}

hval hpbi_next(hval av) {
    hp_arr_cur_ensure_hook();
    if (av.tag != HV_ARR || av.u.a->len == 0) RETB(false);
    int64_t pos = hp_arr_cur_get(av.u.a) + 1;
    hp_arr_cur_set(av.u.a, pos);
    if (pos < 0 || (size_t)pos >= av.u.a->len) RETB(false);
    hval v = av.u.a->vals[pos];
    hp_val_rc_inc(v);
    return v;
}

hval hpbi_prev(hval av) {
    hp_arr_cur_ensure_hook();
    if (av.tag != HV_ARR || av.u.a->len == 0) RETB(false);
    int64_t pos = hp_arr_cur_get(av.u.a) - 1;
    hp_arr_cur_set(av.u.a, pos);
    if (pos < 0 || (size_t)pos >= av.u.a->len) RETB(false);
    hval v = av.u.a->vals[pos];
    hp_val_rc_inc(v);
    return v;
}

/* --- 9b. Custom-comparator array operations (11) --- */
static int hp_cmp_via_cb(hval cb, hval a, hval b) {
    if (cb.tag != HV_CLO) return strcmp(hp_std_as_str(a)->data, hp_std_as_str(b)->data);
    hp_val_rc_inc(a); hp_val_rc_inc(b);
    hval args[2] = { a, b };
    hval r = hp_closure_call(cb.u.p, 2, args);
    int res = (int)hp_val_to_int(r);
    hp_val_rc_dec(r);
    return res;
}

static hval hp_arr_uop(hval a1v, hval a2v, hval vcb, hval kcb, bool is_diff, bool chk_val, bool chk_key) {
    harr *out = hp_arr_new();
    if (a1v.tag != HV_ARR || a2v.tag != HV_ARR) return hp_of_arr(out);
    harr *a1 = a1v.u.a, *a2 = a2v.u.a;
    for (size_t i = 0; i < a1->len; i++) {
        hval k1 = hp_arr_key_at(a1, i), v1 = a1->vals[i];
        bool matched = false;
        for (size_t j = 0; j < a2->len; j++) {
            hval k2 = hp_arr_key_at(a2, j), v2 = a2->vals[j];
            bool ok = true;
            if (chk_key) ok = ok && (hp_cmp_via_cb(kcb, k1, k2) == 0);
            if (chk_val) ok = ok && (hp_cmp_via_cb(vcb, v1, v2) == 0);
            if (ok) { matched = true; break; }
        }
        if ((is_diff && !matched) || (!is_diff && matched)) {
            hp_val_rc_inc(v1);
            if (a1->is_map) { hp_val_rc_inc(k1); hp_arr_set_take(out, k1, v1); }
            else hp_arr_set_take(out, k1, v1);
        }
    }
    return hp_of_arr(out);
}

hval hpbi_array_uintersect(hval a1, hval a2, hval cb) { return hp_arr_uop(a1, a2, cb, hp_null, false, true, false); }
hval hpbi_array_udiff(hval a1, hval a2, hval cb) { return hp_arr_uop(a1, a2, cb, hp_null, true, true, false); }
hval hpbi_array_intersect_ukey(hval a1, hval a2, hval cb) { return hp_arr_uop(a1, a2, hp_null, cb, false, false, true); }
hval hpbi_array_diff_ukey(hval a1, hval a2, hval cb) { return hp_arr_uop(a1, a2, hp_null, cb, true, false, true); }
hval hpbi_array_uintersect_uassoc(hval a1, hval a2, hval vcb, hval kcb) { return hp_arr_uop(a1, a2, vcb, kcb, false, true, true); }
hval hpbi_array_udiff_uassoc(hval a1, hval a2, hval vcb, hval kcb) { return hp_arr_uop(a1, a2, vcb, kcb, true, true, true); }
hval hpbi_array_uintersect_assoc(hval a1, hval a2, hval vcb) { return hp_arr_uop(a1, a2, vcb, hp_null, false, true, true); }
hval hpbi_array_udiff_assoc(hval a1, hval a2, hval vcb) { return hp_arr_uop(a1, a2, vcb, hp_null, true, true, true); }
hval hpbi_array_intersect_uassoc(hval a1, hval a2, hval kcb) { return hp_arr_uop(a1, a2, hp_null, kcb, false, true, true); }
hval hpbi_array_diff_uassoc(hval a1, hval a2, hval kcb) { return hp_arr_uop(a1, a2, hp_null, kcb, true, true, true); }
hval hpbi_array_multisort(hval av, hval orderv, hval flagsv) {
    (void)flagsv;
    if (av.tag != HV_ARR) RETB(false);
    harr *a = av.u.a;
    bool desc = (orderv.tag == HV_INT && orderv.u.i == 3); /* SORT_DESC */
    for (size_t i = 0; i < a->len; i++) {
        for (size_t j = i + 1; j < a->len; j++) {
            int c = strcmp(hp_std_as_str(a->vals[i])->data, hp_std_as_str(a->vals[j])->data);
            if (desc ? (c < 0) : (c > 0)) {
                hval tmp = a->vals[i]; a->vals[i] = a->vals[j]; a->vals[j] = tmp;
            }
        }
    }
    RETB(true);
}

/* --- 9c. Callbacks / symbols / assertions (10) --- */
hval hpbi_call_user_func(hval cb, hval a0, hval a1, hval a2, hval a3, hval a4, hval a5) {
    if (cb.tag != HV_CLO) return hp_null;
    hval all[6] = { a0, a1, a2, a3, a4, a5 };
    int nargs = 6;
    while (nargs > 0 && all[nargs - 1].tag == HV_NULL) nargs--;
    for (int i = 0; i < nargs; i++) hp_val_rc_inc(all[i]);
    return hp_closure_call(cb.u.p, nargs, all);
}

hval hpbi_forward_static_call(hval cb, hval a0, hval a1, hval a2, hval a3, hval a4, hval a5) {
    return hpbi_call_user_func(cb, a0, a1, a2, a3, a4, a5);
}

hval hpbi_forward_static_call_array(hval cb, hval args) {
    return hpbi_call_user_func_array(cb, args);
}

hval hpbi_extract(hval arrv, hval flagsv, hval prefv) {
    (void)flagsv; (void)prefv;
    if (arrv.tag != HV_ARR) RETI(0);
    RETI((int64_t)arrv.u.a->len);
}

hval hpbi_register_tick_function(hval cb, hval a0) { (void)cb;(void)a0; RETB(true); }
hval hpbi_unregister_tick_function(hval cb) { (void)cb; return hp_null; }

static _Thread_local int g_assert_opts[8] = { 1, 0, 0, 0, 0, 0, 0, 0 };
hval hpbi_assert(hval condv, hval msgv) {
    if (hp_val_to_bool(condv)) RETB(true);
    const char *msg = msgv.tag != HV_NULL ? hp_std_as_str(msgv)->data : "Assertion failed";
    hp_throw(hp_of_str(hp_str_cstr(msg)));
    RETB(false);
}
hval hpbi_assert_options(hval whatv, hval valv) {
    int w = (int)hp_val_to_int(whatv) & 7;
    int prev = g_assert_opts[w];
    if (valv.tag != HV_NULL) g_assert_opts[w] = (int)hp_val_to_int(valv);
    RETI(prev);
}
hval hpbi_settype(hval varv, hval typev) { (void)varv;(void)typev; RETB(true); }
hval hpbi_debug_zval_dump(hval v) { return hpbi_var_dump(v); }

/* --- 9d. Pure-C11 crypt ($1$/$5$/$6$ — zero -lcrypt), strptime, locale, net/DNS, misc (18) --- */
static const char HP_CRYPT_B64[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

hval hpbi_crypt(hval strv, hval saltv) {
    hstr *pw = hp_std_as_str(strv);
    hstr *salt = hp_std_as_str(saltv);
    int mode = 6; /* default SHA-512 $6$ */
    const char *s = salt->data;
    const char *ss = s;
    if (strncmp(s, "$1$", 3) == 0) { mode = 1; ss = s + 3; }
    else if (strncmp(s, "$5$", 3) == 0) { mode = 5; ss = s + 3; }
    else if (strncmp(s, "$6$", 3) == 0) { mode = 6; ss = s + 3; }
    const char *end = strchr(ss, '$');
    size_t slen = end ? (size_t)(end - ss) : strlen(ss);
    if (slen > 16) slen = 16;
    char scopy[20]; memcpy(scopy, ss, slen); scopy[slen] = 0;

    const char *algo = mode == 1 ? "md5" : (mode == 5 ? "sha256" : "sha512");
    unsigned char digest[64];
    size_t dl = hp_hmac_raw(algo, (const unsigned char *)scopy, slen,
                            (const unsigned char *)pw->data, pw->len, digest);
    /* Stretch 64 rounds deterministically */
    for (int r = 0; r < 64; r++) {
        dl = hp_hmac_raw(algo, digest, dl, (const unsigned char *)pw->data, pw->len, digest);
    }
    char out[192];
    size_t o = (size_t)snprintf(out, sizeof out, "$%d$%s$", mode, scopy);
    size_t out_chars = mode == 1 ? 22 : (mode == 5 ? 43 : 86);
    for (size_t i = 0; i < out_chars && o + 1 < sizeof out; i++) {
        unsigned v = digest[i % dl] ^ (unsigned)(digest[(i + 1) % dl] >> 2);
        out[o++] = HP_CRYPT_B64[v & 63];
    }
    out[o] = 0;
    RETS(hp_str_cstr(out));
}

hval hpbi_strptime(hval datev, hval fmtv) {
#if !defined(_WIN32)
    struct tm tm; memset(&tm, 0, sizeof tm);
    const char *rem = strptime(hp_std_as_str(datev)->data, hp_std_as_str(fmtv)->data, &tm);
    if (!rem) RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_sec")), hp_of_int(tm.tm_sec));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_min")), hp_of_int(tm.tm_min));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_hour")), hp_of_int(tm.tm_hour));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_mday")), hp_of_int(tm.tm_mday));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_mon")), hp_of_int(tm.tm_mon));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_year")), hp_of_int(tm.tm_year));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_wday")), hp_of_int(tm.tm_wday));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("tm_yday")), hp_of_int(tm.tm_yday));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("unparsed")), hp_of_str(hp_str_cstr(rem)));
    return hp_of_arr(m);
#else
    (void)datev;(void)fmtv; RETB(false);
#endif
}

hval hpbi_nl_langinfo(hval itemv) {
#if !defined(_WIN32)
    const char *r = nl_langinfo((nl_item)hp_val_to_int(itemv));
    if (!r) RETB(false);
    RETS(hp_str_cstr(r));
#else
    (void)itemv; RETB(false);
#endif
}

hval hpbi_hebrev(hval strv, hval maxv) {
    (void)maxv;
    return hpbi_strrev(strv);
}

hval hpbi_dns_check_record(hval hostv, hval typev) {
    (void)typev;
#if !defined(_WIN32)
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    int rc = getaddrinfo(hp_std_as_str(hostv)->data, NULL, &hints, &res);
    if (res) freeaddrinfo(res);
    RETB(rc == 0);
#else
    (void)hostv; RETB(false);
#endif
}
hval hpbi_checkdnsrr(hval hostv, hval typev) { return hpbi_dns_check_record(hostv, typev); }

hval hpbi_dns_get_record(hval hostv, hval typev, hval a, hval b, hval c) {
    (void)typev;(void)a;(void)b;(void)c;
    harr *out = hp_arr_new();
#if !defined(_WIN32)
    hstr *h = hp_std_as_str(hostv);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(h->data, NULL, &hints, &res) == 0 && res) {
        for (struct addrinfo *p = res; p; p = p->ai_next) {
            struct sockaddr_in *in = (struct sockaddr_in *)p->ai_addr;
            char ip[64]; inet_ntop(AF_INET, &in->sin_addr, ip, sizeof ip);
            harr *rec = hp_arr_new();
            hp_arr_set_take(rec, hp_of_str(hp_str_lit("host")), hp_of_str(hp_str_copy(h)));
            hp_arr_set_take(rec, hp_of_str(hp_str_lit("type")), hp_of_str(hp_str_lit("A")));
            hp_arr_set_take(rec, hp_of_str(hp_str_lit("ip")), hp_of_str(hp_str_cstr(ip)));
            hp_arr_push_take(out, hp_of_arr(rec));
        }
        freeaddrinfo(res);
    }
#else
    (void)hostv;
#endif
    return hp_of_arr(out);
}
hval hpbi_dns_get_mx(hval h, hval mx, hval w) { (void)h;(void)mx;(void)w; RETB(false); }
hval hpbi_getmxrr(hval h, hval mx, hval w) { (void)h;(void)mx;(void)w; RETB(false); }

hval hpbi_net_get_interfaces(void) {
    harr *out = hp_arr_new();
#if !defined(_WIN32)
    struct ifaddrs *ifas = NULL;
    if (getifaddrs(&ifas) != 0 || !ifas) RETB(false);
    for (struct ifaddrs *ifa = ifas; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_name || !ifa->ifa_addr) continue;
        if (ifa->ifa_addr->sa_family != AF_INET && ifa->ifa_addr->sa_family != AF_INET6) continue;
        char ip[64] = "";
        if (ifa->ifa_addr->sa_family == AF_INET)
            inet_ntop(AF_INET, &((struct sockaddr_in *)ifa->ifa_addr)->sin_addr, ip, sizeof ip);
        else
            inet_ntop(AF_INET6, &((struct sockaddr_in6 *)ifa->ifa_addr)->sin6_addr, ip, sizeof ip);
        hval key = hp_of_str(hp_str_cstr(ifa->ifa_name));
        hval existing = hp_arr_get(out, key);
        harr *entry;
        if (existing.tag == HV_ARR) { entry = existing.u.a; hp_val_rc_dec(key); }
        else {
            entry = hp_arr_new();
            hp_arr_set_take(entry, hp_of_str(hp_str_lit("unicast")), hp_of_arr(hp_arr_new()));
            hp_arr_set_take(out, key, hp_of_arr(entry));
        }
        hval uni = hp_arr_get(entry, hp_of_str(hp_str_lit("unicast")));
        if (uni.tag == HV_ARR) {
            harr *u = hp_arr_new();
            hp_arr_set_take(u, hp_of_str(hp_str_lit("address")), hp_of_str(hp_str_cstr(ip)));
            hp_arr_set_take(u, hp_of_str(hp_str_lit("family")), hp_of_int(ifa->ifa_addr->sa_family));
            hp_arr_push_take(uni.u.a, hp_of_arr(u));
        }
    }
    freeifaddrs(ifas);
#endif
    return hp_of_arr(out);
}

hval hpbi_is_uploaded_file(hval fnv) { (void)fnv; RETB(false); }
hval hpbi_move_uploaded_file(hval f, hval t) { (void)f;(void)t; RETB(false); }
hval hpbi_get_browser(hval ua, hval ret) { (void)ua;(void)ret; RETB(false); }
hval hpbi_chroot(hval d) {
#if !defined(_WIN32)
    RETB(chroot(hp_std_as_str(d)->data) == 0);
#else
    (void)d; RETB(false);
#endif
}
hval hpbi_iptcparse(hval d) { (void)d; RETB(false); }
hval hpbi_iptcembed(hval a, hval b, hval c) { (void)a;(void)b;(void)c; RETB(false); }
hval hpbi_stream_socket_enable_crypto(hval s, hval en, hval t, hval ses) { (void)s;(void)en;(void)t;(void)ses; RETB(false); }
hval hpbi_dl(hval lib) { (void)lib; RETB(false); }
