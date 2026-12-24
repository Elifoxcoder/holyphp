/* hphp_php_core.c — Stock PHP stdlib Milestone 1 + layered YAML package config + mail().
 *
 * Included at the bottom of hphp_std.c so it shares the core hval/hstr/harr
 * helpers, g_files[] handle table, and MD5/SHA-1/SHA-256 digest functions
 * with zero extra static archive symbols or external library dependencies.
 */
#if !defined(_WIN32)
#include <dirent.h>
#include <fnmatch.h>
#include <sys/statvfs.h>
#include <sys/file.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/times.h>
#endif

/* =====================================================================
 * 0. Helpers & stdout / output-buffering hook
 * ===================================================================== */
static inline void hp_buf_free(Buf *b) {
    if (b) { free(b->data); b->data = NULL; b->len = b->cap = 0; }
}
#undef buf_free
#define buf_free hp_buf_free

extern bool (*hp_ob_hook)(const char *data, size_t len);

#define HP_OB_MAX 32
typedef struct {
    Buf buf;
    char name[64];
} HpObLevel;
static _Thread_local HpObLevel g_ob_stack[HP_OB_MAX];
static _Thread_local int g_ob_depth = 0;

static bool hp_ob_capture_cb(const char *data, size_t len) {
    if (g_ob_depth <= 0 || !data || len == 0) return false;
    hbuf_write(&g_ob_stack[g_ob_depth - 1].buf, data, len);
    return true;
}

static void hp_stdout_write(const char *data, size_t len) {
    if (__builtin_expect(hp_ob_hook != NULL, 0) && hp_ob_hook(data, len)) return;
    fwrite(data, 1, len, stdout);
}

static hstr *hp_bytes_to_hex(const unsigned char *d, size_t n) {
    static const char hx[] = "0123456789abcdef";
    char *out = malloc(n * 2 + 1);
    for (size_t i = 0; i < n; i++) {
        out[i * 2] = hx[(d[i] >> 4) & 0xF];
        out[i * 2 + 1] = hx[d[i] & 0xF];
    }
    out[n * 2] = 0;
    hstr *r = hp_str_new(out, n * 2);
    free(out);
    return r;
}

static inline FILE *hp_file_lookup(hval fh, int *out_idx) {
    int64_t idx = hp_val_to_int(fh);
    if (idx <= 0 || idx >= HP_MAX_FILES || !g_file_open[idx]) return NULL;
    if (out_idx) *out_idx = (int)idx;
    return g_files[idx];
}

static inline void hp_file_reset_rbuf(int idx) {
    if (idx > 0 && idx < HP_MAX_FILES) {
        g_fbuf[idx].pos = 0;
        g_fbuf[idx].end = 0;
        g_fbuf[idx].eof = false;
    }
}

static int hp_file_register(FILE *f) {
    if (!f) return -1;
    for (int i = 1; i < HP_MAX_FILES; i++) {
        if (!g_file_open[i]) {
            g_files[i] = f;
            g_file_open[i] = true;
            memset(&g_fbuf[i], 0, sizeof g_fbuf[i]);
            g_fbuf[i].unbuffered = true;
            return i;
        }
    }
    return -1;
}

/* =====================================================================
 * 1. Error, INI & Output Buffering state
 * ===================================================================== */
static _Thread_local int g_last_err_type = 0;
static _Thread_local char g_last_err_msg[512] = "";
static _Thread_local char g_last_err_file[256] = "";
static _Thread_local int g_last_err_line = 0;

static void hp_set_last_error(int type, const char *msg) {
    g_last_err_type = type;
    snprintf(g_last_err_msg, sizeof g_last_err_msg, "%s", msg ? msg : "");
    g_last_err_file[0] = 0;
    g_last_err_line = 0;
}

static int hp_json_last_err = 0;
static _Thread_local int hp_preg_last_err = 0;
static _Thread_local bool hp_gc_is_enabled = true;
static _Thread_local char hp_default_tz[64] = "UTC";
static _Thread_local char hp_mb_encoding[32] = "UTF-8";

typedef struct { char key[64]; char val[256]; char orig[256]; } HpIniEntry;
static _Thread_local HpIniEntry g_ini_entries[64];
static _Thread_local int g_ini_count = 0;

static HpIniEntry *hp_ini_find(const char *k) {
    for (int i = 0; i < g_ini_count; i++) {
        if (strcmp(g_ini_entries[i].key, k) == 0) return &g_ini_entries[i];
    }
    return NULL;
}

hval hpbi_ob_start(hval cb) {
    (void)cb;
    if (g_ob_depth >= HP_OB_MAX) RETB(false);
    HpObLevel *lvl = &g_ob_stack[g_ob_depth++];
    buf_init(&lvl->buf);
    snprintf(lvl->name, sizeof lvl->name, "default output handler");
    hp_ob_hook = hp_ob_capture_cb;
    RETB(true);
}

hval hpbi_ob_get_contents(void) {
    if (g_ob_depth <= 0) RETB(false);
    Buf *b = &g_ob_stack[g_ob_depth - 1].buf;
    RETS(hp_str_new(b->data ? b->data : "", b->len));
}

hval hpbi_ob_get_length(void) {
    if (g_ob_depth <= 0) RETB(false);
    RETI((int64_t)g_ob_stack[g_ob_depth - 1].buf.len);
}

hval hpbi_ob_get_level(void) {
    RETI((int64_t)g_ob_depth);
}

hval hpbi_ob_clean(void) {
    if (g_ob_depth <= 0) RETB(false);
    Buf *b = &g_ob_stack[g_ob_depth - 1].buf;
    b->len = 0;
    if (b->data) b->data[0] = 0;
    RETB(true);
}

hval hpbi_ob_flush(void) {
    if (g_ob_depth <= 0) RETB(false);
    Buf *b = &g_ob_stack[g_ob_depth - 1].buf;
    if (b->len > 0) {
        if (g_ob_depth >= 2) {
            hbuf_write(&g_ob_stack[g_ob_depth - 2].buf, b->data, b->len);
        } else {
            fwrite(b->data, 1, b->len, stdout);
        }
        b->len = 0;
        if (b->data) b->data[0] = 0;
    }
    RETB(true);
}

hval hpbi_ob_end_clean(void) {
    if (g_ob_depth <= 0) RETB(false);
    g_ob_depth--;
    buf_free(&g_ob_stack[g_ob_depth].buf);
    if (g_ob_depth == 0) hp_ob_hook = NULL;
    RETB(true);
}

hval hpbi_ob_get_clean(void) {
    if (g_ob_depth <= 0) RETB(false);
    g_ob_depth--;
    Buf *b = &g_ob_stack[g_ob_depth].buf;
    hstr *r = hp_str_new(b->data ? b->data : "", b->len);
    buf_free(b);
    if (g_ob_depth == 0) hp_ob_hook = NULL;
    RETS(r);
}

hval hpbi_ob_end_flush(void) {
    if (g_ob_depth <= 0) RETB(false);
    hpbi_ob_flush();
    return hpbi_ob_end_clean();
}

hval hpbi_ob_get_flush(void) {
    if (g_ob_depth <= 0) RETB(false);
    hval s = hpbi_ob_get_contents();
    hpbi_ob_end_flush();
    return s;
}

hval hpbi_ob_list_handlers(void) {
    harr *a = hp_arr_new();
    for (int i = 0; i < g_ob_depth; i++) {
        hp_arr_push_take(a, hp_of_str(hp_str_cstr(g_ob_stack[i].name)));
    }
    return hp_of_arr(a);
}

hval hpbi_error_get_last(void) {
    if (g_last_err_type == 0 && !g_last_err_msg[0]) return hp_null;
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("type")), hp_of_int(g_last_err_type));
    hp_arr_set(a, hp_of_str(hp_str_lit("message")), hp_of_str(hp_str_cstr(g_last_err_msg)));
    hp_arr_set(a, hp_of_str(hp_str_lit("file")), hp_of_str(hp_str_cstr(g_last_err_file)));
    hp_arr_set(a, hp_of_str(hp_str_lit("line")), hp_of_int(g_last_err_line));
    return hp_of_arr(a);
}

hval hpbi_error_clear_last(void) {
    g_last_err_type = 0;
    g_last_err_msg[0] = 0;
    g_last_err_file[0] = 0;
    g_last_err_line = 0;
    return hp_null;
}

hval hpbi_trigger_error(hval msg, hval level) {
    hstr *m = hp_std_as_str(msg);
    int lvl = level.tag == HV_NULL ? 1024 : (int)hp_val_to_int(level);
    hp_set_last_error(lvl, m->data);
    RETB(true);
}

hval hpbi_user_error(hval msg, hval level) {
    return hpbi_trigger_error(msg, level);
}

hval hpbi_error_log(hval msg, hval type, hval dest) {
    hstr *m = hp_std_as_str(msg);
    int t = type.tag == HV_NULL ? 0 : (int)hp_val_to_int(type);
    if (t == 3 && dest.tag == HV_STR) {
        FILE *f = fopen(dest.u.s->data, "ab");
        if (!f) RETB(false);
        fwrite(m->data, 1, m->len, f);
        fclose(f);
        RETB(true);
    }
    fwrite(m->data, 1, m->len, stderr);
    fputc('\n', stderr);
    RETB(true);
}

hval hpbi_ini_get(hval key) {
    hstr *k = hp_std_as_str(key);
    HpIniEntry *e = hp_ini_find(k->data);
    if (e) RETS(hp_str_cstr(e->val));
    if (strcmp(k->data, "date.timezone") == 0) RETS(hp_str_cstr(hp_default_tz));
    if (strcmp(k->data, "memory_limit") == 0) RETS(hp_str_lit("512M"));
    if (strcmp(k->data, "max_execution_time") == 0) RETS(hp_str_lit("0"));
    if (strcmp(k->data, "default_charset") == 0) RETS(hp_str_lit("UTF-8"));
    RETS(hp_str_lit(""));
}

hval hpbi_ini_set(hval key, hval val) {
    hstr *k = hp_std_as_str(key);
    hstr *v = hp_std_as_str(val);
    HpIniEntry *e = hp_ini_find(k->data);
    char prev[256] = "";
    if (e) {
        snprintf(prev, sizeof prev, "%s", e->val);
        snprintf(e->val, sizeof e->val, "%s", v->data);
    } else if (g_ini_count < 64) {
        e = &g_ini_entries[g_ini_count++];
        snprintf(e->key, sizeof e->key, "%s", k->data);
        snprintf(e->orig, sizeof e->orig, "%s", "");
        snprintf(e->val, sizeof e->val, "%s", v->data);
    }
    if (strcmp(k->data, "date.timezone") == 0 && v->len < sizeof hp_default_tz) {
        snprintf(hp_default_tz, sizeof hp_default_tz, "%s", v->data);
    }
    RETS(hp_str_cstr(prev));
}

hval hpbi_ini_restore(hval key) {
    hstr *k = hp_std_as_str(key);
    HpIniEntry *e = hp_ini_find(k->data);
    if (e) snprintf(e->val, sizeof e->val, "%s", e->orig);
    return hp_null;
}

hval hpbi_ini_parse_quantity(hval val) {
    hstr *s = hp_std_as_str(val);
    const char *p = s->data;
    while (*p && isspace((unsigned char)*p)) p++;
    char *end = NULL;
    int64_t n = (int64_t)strtoll(p, &end, 0);
    if (!end || end == p) RETI(0);
    while (*end && isspace((unsigned char)*end)) end++;
    switch (tolower((unsigned char)*end)) {
    case 'k': n *= 1024LL; break;
    case 'm': n *= 1024LL * 1024LL; break;
    case 'g': n *= 1024LL * 1024LL * 1024LL; break;
    default: break;
    }
    RETI(n);
}

/* =====================================================================
 * 2. Layered YAML Package Config System + mail()
 *    Priority: HPHP_<PKG>_<KEY> env
 *           > <project>/config/<pkg>.local.yaml
 *           > <project>/config/<pkg>.yaml
 *           > ~/.config/hphp/packages/<pkg>.yaml
 *           > packages/lib/<pkg>/config.default.yaml
 * ===================================================================== */
static void hp_expand_env_vars(const char *in, char *out, size_t cap) {
    size_t oi = 0;
    for (size_t i = 0; in[i] && oi + 1 < cap; ) {
        if (in[i] == '$' && in[i + 1] == '{') {
            const char *end = strchr(in + i + 2, '}');
            if (end && end > in + i + 2) {
                char vname[128];
                size_t vl = (size_t)(end - (in + i + 2));
                if (vl >= sizeof vname) vl = sizeof vname - 1;
                memcpy(vname, in + i + 2, vl);
                vname[vl] = 0;
                const char *ev = getenv(vname);
                if (ev) {
                    size_t el = strlen(ev);
                    if (oi + el >= cap) el = cap - 1 - oi;
                    memcpy(out + oi, ev, el);
                    oi += el;
                }
                i = (size_t)(end - in) + 1;
                continue;
            }
        }
        out[oi++] = in[i++];
    }
    out[oi] = 0;
}

static bool hp_yaml_trim_unquote(const char *raw, char *out, size_t cap) {
    while (*raw && isspace((unsigned char)*raw)) raw++;
    size_t n = strlen(raw);
    while (n > 0 && isspace((unsigned char)raw[n - 1])) n--;
    if (n >= 2 && ((raw[0] == '"' && raw[n - 1] == '"') || (raw[0] == '\'' && raw[n - 1] == '\''))) {
        raw++;
        n -= 2;
    }
    char tmp[1024];
    if (n >= sizeof tmp) n = sizeof tmp - 1;
    memcpy(tmp, raw, n);
    tmp[n] = 0;
    hp_expand_env_vars(tmp, out, cap);
    return true;
}

static void hp_yaml_strip_comment(char *line) {
    bool in_s = false, in_d = false;
    for (size_t i = 0; line[i]; i++) {
        if (line[i] == '\\' && in_d && line[i + 1]) { i++; continue; }
        if (line[i] == '\'' && !in_d) in_s = !in_s;
        else if (line[i] == '"' && !in_s) in_d = !in_d;
        else if (line[i] == '#' && !in_s && !in_d && (i == 0 || isspace((unsigned char)line[i - 1]))) {
            line[i] = 0;
            return;
        }
    }
}

static void hp_yaml_merge_file(const char *path, harr *map) {
    if (!path || !*path) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        hp_yaml_strip_comment(line);
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p || *p == '-') continue;
        char *colon = strchr(p, ':');
        if (!colon || colon == p) continue;
        *colon = 0;
        char key[128];
        size_t kl = strlen(p);
        while (kl > 0 && isspace((unsigned char)p[kl - 1])) kl--;
        if (kl == 0 || kl >= sizeof key) continue;
        memcpy(key, p, kl);
        key[kl] = 0;
        char val[1024];
        hp_yaml_trim_unquote(colon + 1, val, sizeof val);
        hp_arr_set(map, hp_of_str(hp_str_cstr(key)), hp_of_str(hp_str_cstr(val)));
    }
    fclose(f);
}

static bool hp_file_exists_plain(const char *path) {
    if (!path || !*path) return false;
#if defined(_WIN32)
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
#endif
}

static bool hp_find_project_root_rt(char *out, size_t cap) {
    char cur[1024];
#if defined(_WIN32)
    if (!_getcwd(cur, (int)sizeof cur)) return false;
#else
    if (!getcwd(cur, sizeof cur)) return false;
#endif
    for (int depth = 0; depth < 32; depth++) {
        char cand1[1152], cand2[1152];
        snprintf(cand1, sizeof cand1, "%s/hphp.yaml", cur);
        snprintf(cand2, sizeof cand2, "%s/hphp.json", cur);
        if (hp_file_exists_plain(cand1) || hp_file_exists_plain(cand2)) {
            snprintf(out, cap, "%s", cur);
            return true;
        }
        char *slash = strrchr(cur, '/');
#if defined(_WIN32)
        char *bs = strrchr(cur, '\\');
        if (bs && (!slash || bs > slash)) slash = bs;
#endif
        if (!slash || slash == cur) break;
        *slash = 0;
    }
    return false;
}

static void hp_global_pkg_config_path(const char *pkg, char *out, size_t cap) {
#if defined(_WIN32)
    const char *ad = getenv("APPDATA");
    if (ad && *ad) snprintf(out, cap, "%s\\hphp\\packages\\%s.yaml", ad, pkg);
    else snprintf(out, cap, "hphp\\packages\\%s.yaml", pkg);
#else
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        snprintf(out, cap, "%s/hphp/packages/%s.yaml", xdg, pkg);
    } else {
        const char *home = getenv("HOME");
        if (home && *home) snprintf(out, cap, "%s/.config/hphp/packages/%s.yaml", home, pkg);
        else snprintf(out, cap, ".config/hphp/packages/%s.yaml", pkg);
    }
#endif
}

static void hp_apply_env_overrides(const char *pkg, harr *map) {
    char prefix[128];
    size_t pi = 0;
    prefix[pi++] = 'H'; prefix[pi++] = 'P'; prefix[pi++] = 'H'; prefix[pi++] = 'P'; prefix[pi++] = '_';
    for (size_t i = 0; pkg[i] && pi + 2 < sizeof prefix; i++) {
        char c = pkg[i];
        prefix[pi++] = (char)(c == '-' ? '_' : toupper((unsigned char)c));
    }
    prefix[pi++] = '_';
    prefix[pi] = 0;
#if !defined(_WIN32)
    extern char **environ;
    if (!environ) return;
    for (char **ep = environ; *ep; ep++) {
        if (strncmp(*ep, prefix, pi) != 0) continue;
        const char *eq = strchr(*ep, '=');
        if (!eq) continue;
        const char *kstart = *ep + pi;
        size_t kl = (size_t)(eq - kstart);
        if (kl == 0 || kl >= 120) continue;
        char kbuf[128];
        for (size_t i = 0; i < kl; i++) kbuf[i] = (char)tolower((unsigned char)kstart[i]);
        kbuf[kl] = 0;
        hp_arr_set(map, hp_of_str(hp_str_cstr(kbuf)), hp_of_str(hp_str_cstr(eq + 1)));
    }
#endif
}

hval hpbi_pkg_config_path(hval pkgv, hval is_global) {
    hstr *pkg = hp_std_as_str(pkgv);
    char out[1280];
    if (hp_val_to_bool(is_global)) {
        hp_global_pkg_config_path(pkg->data, out, sizeof out);
    } else {
        char root[1024];
        if (hp_find_project_root_rt(root, sizeof root)) {
            snprintf(out, sizeof out, "%s/config/%s.yaml", root, pkg->data);
        } else {
            snprintf(out, sizeof out, "config/%s.yaml", pkg->data);
        }
    }
    RETS(hp_str_cstr(out));
}

hval hpbi_pkg_config_all(hval pkgv) {
    hstr *pkg = hp_std_as_str(pkgv);
    harr *map = hp_arr_new();

    /* Layer 5: package bundled defaults */
    char p[1280], root[1024];
    bool has_root = hp_find_project_root_rt(root, sizeof root);
    if (has_root) {
        snprintf(p, sizeof p, "%s/.hphp/packages/%s/config.default.yaml", root, pkg->data);
        hp_yaml_merge_file(p, map);
        snprintf(p, sizeof p, "%s/packages/lib/%s/config.default.yaml", root, pkg->data);
        hp_yaml_merge_file(p, map);
    }
    snprintf(p, sizeof p, "packages/lib/%s/config.default.yaml", pkg->data);
    hp_yaml_merge_file(p, map);

    /* Layer 4: global user package config */
    hp_global_pkg_config_path(pkg->data, p, sizeof p);
    hp_yaml_merge_file(p, map);

    /* Layer 3: project package config */
    if (has_root) {
        snprintf(p, sizeof p, "%s/config/%s.yaml", root, pkg->data);
        hp_yaml_merge_file(p, map);
    } else {
        snprintf(p, sizeof p, "config/%s.yaml", pkg->data);
        hp_yaml_merge_file(p, map);
    }

    /* Layer 2: project local override (gitignored secrets) */
    if (has_root) {
        snprintf(p, sizeof p, "%s/config/%s.local.yaml", root, pkg->data);
        hp_yaml_merge_file(p, map);
    } else {
        snprintf(p, sizeof p, "config/%s.local.yaml", pkg->data);
        hp_yaml_merge_file(p, map);
    }

    /* Layer 1: environment variables HPHP_<PKG>_<KEY> */
    hp_apply_env_overrides(pkg->data, map);
    return hp_of_arr(map);
}

hval hpbi_pkg_config_get(hval pkgv, hval keyv, hval defv) {
    hstr *key = hp_std_as_str(keyv);
    hval all = hpbi_pkg_config_all(pkgv);
    hval k = hp_of_str(key);
    if (all.tag == HV_ARR && hp_arr_has(all.u.a, k)) {
        return hp_arr_get(all.u.a, k);
    }
    return defv;
}

static const char *hp_mail_cfg(harr *cfg, const char *key, const char *fallback) {
    hval kv = hp_of_str(hp_str_cstr(key));
    if (cfg && hp_arr_has(cfg, kv)) {
        hval v = hp_arr_get(cfg, kv);
        if (v.tag == HV_STR && v.u.s) return v.u.s->data;
    }
    return fallback;
}

hval hpbi_mail(hval tov, hval subjv, hval msgv, hval hdrsv, hval paramsv) {
    (void)paramsv;
    hstr *to = hp_std_as_str(tov);
    hstr *subj = hp_std_as_str(subjv);
    hstr *msg = hp_std_as_str(msgv);
    hval cfgv = hpbi_pkg_config_all(hp_of_str(hp_str_lit("mail")));
    harr *cfg = cfgv.tag == HV_ARR ? cfgv.u.a : NULL;
    const char *driver = hp_mail_cfg(cfg, "driver", "");
    if (!driver || !*driver) {
        hp_set_last_error(2, "mail() is not configured: run 'hphp config init mail' or set HPHP_MAIL_DRIVER");
        RETB(false);
    }

    Buf raw;
    buf_init(&raw);
    const char *from_addr = hp_mail_cfg(cfg, "from_address", "noreply@localhost");
    buf_printf(&raw, "From: %s\r\nTo: %.*s\r\nSubject: %.*s\r\n",
               from_addr, (int)to->len, to->data, (int)subj->len, subj->data);
    if (hdrsv.tag == HV_STR && hdrsv.u.s->len > 0) {
        buf_write(&raw, hdrsv.u.s->data, hdrsv.u.s->len);
        buf_puts(&raw, "\r\n");
    } else if (hdrsv.tag == HV_ARR && hdrsv.u.a) {
        harr *ha = hdrsv.u.a;
        for (size_t i = 0; i < ha->len; i++) {
            hstr *k = ha->is_map ? hp_val_to_str(ha->keys[i]) : NULL;
            hstr *v = hp_val_to_str(ha->vals[i]);
            if (k) buf_printf(&raw, "%.*s: %.*s\r\n", (int)k->len, k->data, (int)v->len, v->data);
            else buf_printf(&raw, "%.*s\r\n", (int)v->len, v->data);
        }
    }
    buf_puts(&raw, "\r\n");
    buf_write(&raw, msg->data, msg->len);

    if (strcmp(driver, "log") == 0 || strcmp(driver, "file") == 0) {
        const char *lpath = hp_mail_cfg(cfg, "log_path", "mail.log");
        FILE *f = fopen(lpath, "ab");
        if (!f) {
            buf_free(&raw);
            hp_set_last_error(2, "mail(): failed to open log_path for writing");
            RETB(false);
        }
        fprintf(f, "--- HolyPHP Mail ---\n%.*s\n\n", (int)raw.len, raw.data);
        fclose(f);
        buf_free(&raw);
        RETB(true);
    }

#if !defined(_WIN32)
    if (strcmp(driver, "sendmail") == 0) {
        const char *sm = hp_mail_cfg(cfg, "sendmail_path", "/usr/sbin/sendmail -t -i");
        FILE *p = popen(sm, "w");
        if (!p) {
            buf_free(&raw);
            hp_set_last_error(2, "mail(): failed to invoke sendmail");
            RETB(false);
        }
        fwrite(raw.data, 1, raw.len, p);
        fputc('\n', p);
        int rc = pclose(p);
        buf_free(&raw);
        RETB(rc == 0);
    }

    if (strcmp(driver, "smtp") == 0) {
        const char *host = hp_mail_cfg(cfg, "host", "127.0.0.1");
        const char *port = hp_mail_cfg(cfg, "port", "25");
        struct addrinfo hints, *res = NULL;
        memset(&hints, 0, sizeof hints);
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host, port, &hints, &res) != 0 || !res) {
            buf_free(&raw);
            hp_set_last_error(2, "mail(): SMTP host lookup failed");
            RETB(false);
        }
        int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        bool ok = false;
        if (fd >= 0 && connect(fd, res->ai_addr, res->ai_addrlen) == 0) {
            char rb[1024];
            if (recv(fd, rb, sizeof rb, 0) > 0) {
                char cmd[512];
                send(fd, "EHLO localhost\r\n", 16, 0);
                recv(fd, rb, sizeof rb, 0);
                int cl = snprintf(cmd, sizeof cmd, "MAIL FROM:<%s>\r\n", from_addr);
                send(fd, cmd, (size_t)cl, 0); recv(fd, rb, sizeof rb, 0);
                cl = snprintf(cmd, sizeof cmd, "RCPT TO:<%.*s>\r\n", (int)to->len, to->data);
                send(fd, cmd, (size_t)cl, 0); recv(fd, rb, sizeof rb, 0);
                send(fd, "DATA\r\n", 6, 0); recv(fd, rb, sizeof rb, 0);
                send(fd, raw.data, raw.len, 0);
                send(fd, "\r\n.\r\n", 5, 0);
                ssize_t nr = recv(fd, rb, sizeof rb - 1, 0);
                if (nr > 0) { rb[nr] = 0; ok = (atoi(rb) >= 200 && atoi(rb) < 300); }
                send(fd, "QUIT\r\n", 6, 0);
            }
            close(fd);
        } else if (fd >= 0) {
            close(fd);
        }
        freeaddrinfo(res);
        buf_free(&raw);
        if (!ok) hp_set_last_error(2, "mail(): SMTP delivery failed");
        RETB(ok);
    }
#endif
    buf_free(&raw);
    hp_set_last_error(2, "mail(): unknown driver (expected log, file, sendmail, or smtp)");
    RETB(false);
}

/* =====================================================================
 * 3. ctype (11/11)
 * ===================================================================== */
static hval hp_ctype_check(hval v, int (*fn)(int)) {
    if (v.tag == HV_INT) {
        int c = (int)v.u.i;
        if (c < -128 || c > 255) RETB(false);
        RETB(fn(c & 0xFF) != 0);
    }
    if (v.tag != HV_STR || !v.u.s || v.u.s->len == 0) RETB(false);
    for (size_t i = 0; i < v.u.s->len; i++) {
        if (!fn((unsigned char)v.u.s->data[i])) RETB(false);
    }
    RETB(true);
}

hval hpbi_ctype_alnum(hval v)  { return hp_ctype_check(v, isalnum); }
hval hpbi_ctype_alpha(hval v)  { return hp_ctype_check(v, isalpha); }
hval hpbi_ctype_cntrl(hval v)  { return hp_ctype_check(v, iscntrl); }
hval hpbi_ctype_digit(hval v)  { return hp_ctype_check(v, isdigit); }
hval hpbi_ctype_graph(hval v)  { return hp_ctype_check(v, isgraph); }
hval hpbi_ctype_lower(hval v)  { return hp_ctype_check(v, islower); }
hval hpbi_ctype_print(hval v)  { return hp_ctype_check(v, isprint); }
hval hpbi_ctype_punct(hval v)  { return hp_ctype_check(v, ispunct); }
hval hpbi_ctype_space(hval v)  { return hp_ctype_check(v, isspace); }
hval hpbi_ctype_upper(hval v)  { return hp_ctype_check(v, isupper); }
hval hpbi_ctype_xdigit(hval v) { return hp_ctype_check(v, isxdigit); }

/* =====================================================================
 * 4. json (3/3) & random (2/2)
 * ===================================================================== */
static bool hp_json_skip_ws(const char *p, size_t n, size_t *i) {
    while (*i < n && (p[*i] == ' ' || p[*i] == '\t' || p[*i] == '\r' || p[*i] == '\n')) (*i)++;
    return *i < n;
}

static bool hp_json_validate_val(const char *p, size_t n, size_t *i, int depth, int max_depth) {
    if (depth >= max_depth) { hp_json_last_err = 1; return false; }
    if (!hp_json_skip_ws(p, n, i)) { hp_json_last_err = 4; return false; }
    char c = p[*i];
    if (c == '"') {
        (*i)++;
        while (*i < n) {
            unsigned char ch = (unsigned char)p[(*i)++];
            if (ch == '"') return true;
            if (ch < 0x20) { hp_json_last_err = 3; return false; }
            if (ch == '\\') {
                if (*i >= n) { hp_json_last_err = 4; return false; }
                char e = p[(*i)++];
                if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' || e == 'n' || e == 'r' || e == 't') continue;
                if (e == 'u') {
                    for (int k = 0; k < 4; k++) {
                        if (*i >= n || !isxdigit((unsigned char)p[(*i)++])) { hp_json_last_err = 4; return false; }
                    }
                    continue;
                }
                hp_json_last_err = 4; return false;
            }
        }
        hp_json_last_err = 4; return false;
    }
    if (c == '[') {
        (*i)++;
        if (!hp_json_skip_ws(p, n, i)) { hp_json_last_err = 4; return false; }
        if (p[*i] == ']') { (*i)++; return true; }
        for (;;) {
            if (!hp_json_validate_val(p, n, i, depth + 1, max_depth)) return false;
            if (!hp_json_skip_ws(p, n, i)) { hp_json_last_err = 4; return false; }
            if (p[*i] == ']') { (*i)++; return true; }
            if (p[*i] != ',') { hp_json_last_err = 4; return false; }
            (*i)++;
        }
    }
    if (c == '{') {
        (*i)++;
        if (!hp_json_skip_ws(p, n, i)) { hp_json_last_err = 4; return false; }
        if (p[*i] == '}') { (*i)++; return true; }
        for (;;) {
            if (!hp_json_skip_ws(p, n, i) || p[*i] != '"') { hp_json_last_err = 4; return false; }
            if (!hp_json_validate_val(p, n, i, depth + 1, max_depth)) return false;
            if (!hp_json_skip_ws(p, n, i) || p[*i] != ':') { hp_json_last_err = 4; return false; }
            (*i)++;
            if (!hp_json_validate_val(p, n, i, depth + 1, max_depth)) return false;
            if (!hp_json_skip_ws(p, n, i)) { hp_json_last_err = 4; return false; }
            if (p[*i] == '}') { (*i)++; return true; }
            if (p[*i] != ',') { hp_json_last_err = 4; return false; }
            (*i)++;
        }
    }
    if (c == 't' && *i + 4 <= n && memcmp(p + *i, "true", 4) == 0) { *i += 4; return true; }
    if (c == 'f' && *i + 5 <= n && memcmp(p + *i, "false", 5) == 0) { *i += 5; return true; }
    if (c == 'n' && *i + 4 <= n && memcmp(p + *i, "null", 4) == 0) { *i += 4; return true; }
    if (c == '-' || isdigit((unsigned char)c)) {
        if (p[*i] == '-') { (*i)++; if (*i >= n || !isdigit((unsigned char)p[*i])) { hp_json_last_err = 4; return false; } }
        if (p[*i] == '0') (*i)++;
        else { while (*i < n && isdigit((unsigned char)p[*i])) (*i)++; }
        if (*i < n && p[*i] == '.') {
            (*i)++;
            if (*i >= n || !isdigit((unsigned char)p[*i])) { hp_json_last_err = 4; return false; }
            while (*i < n && isdigit((unsigned char)p[*i])) (*i)++;
        }
        if (*i < n && (p[*i] == 'e' || p[*i] == 'E')) {
            (*i)++;
            if (*i < n && (p[*i] == '+' || p[*i] == '-')) (*i)++;
            if (*i >= n || !isdigit((unsigned char)p[*i])) { hp_json_last_err = 4; return false; }
            while (*i < n && isdigit((unsigned char)p[*i])) (*i)++;
        }
        return true;
    }
    hp_json_last_err = 4;
    return false;
}

hval hpbi_json_validate(hval s, hval depthv) {
    hstr *x = hp_std_as_str(s);
    int maxd = depthv.tag == HV_NULL ? 512 : (int)hp_val_to_int(depthv);
    if (maxd < 1) maxd = 512;
    hp_json_last_err = 0;
    size_t i = 0;
    bool ok = hp_json_validate_val(x->data, x->len, &i, 0, maxd);
    if (ok) {
        hp_json_skip_ws(x->data, x->len, &i);
        if (i != x->len) { hp_json_last_err = 4; ok = false; }
    }
    RETB(ok);
}

hval hpbi_json_last_error(void) { RETI(hp_json_last_err); }

hval hpbi_json_last_error_msg(void) {
    switch (hp_json_last_err) {
    case 0: RETS(hp_str_lit("No error"));
    case 1: RETS(hp_str_lit("Maximum stack depth exceeded"));
    case 3: RETS(hp_str_lit("Control character error, possibly incorrectly encoded"));
    case 4: RETS(hp_str_lit("Syntax error"));
    default: RETS(hp_str_lit("Unknown error"));
    }
}

hval hpbi_mt_getrandmax(void) { RETI(2147483647LL); }
hval hpbi_getrandmax(void)    { RETI((int64_t)RAND_MAX); }

/* =====================================================================
 * 5. filter (7/7)
 * ===================================================================== */
static bool hp_is_valid_email(const char *s) {
    const char *at = strchr(s, '@');
    if (!at || at == s || strchr(at + 1, '@')) return false;
    const char *dom = at + 1;
    const char *dot = strchr(dom, '.');
    if (!dot || dot == dom || !dot[1] || dom[strlen(dom) - 1] == '.') return false;
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= 32 || c >= 127) return false;
    }
    return true;
}

static bool hp_is_valid_ip(const char *s) {
#if !defined(_WIN32)
    unsigned char buf[16];
    return inet_pton(AF_INET, s, buf) == 1 || inet_pton(AF_INET6, s, buf) == 1;
#else
    unsigned a, b, c, d;
    char extra;
    return sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) == 4 && a < 256 && b < 256 && c < 256 && d < 256;
#endif
}

static bool hp_is_valid_url(const char *s) {
    const char *sc = strstr(s, "://");
    if (!sc || sc == s) return false;
    for (const char *p = s; p < sc; p++) {
        if (!isalnum((unsigned char)*p) && *p != '+' && *p != '-' && *p != '.') return false;
    }
    return sc[3] != 0 && !strchr(s, ' ');
}

static bool hp_is_valid_mac(const char *s) {
    int groups = 0;
    const char *p = s;
    while (*p) {
        if (!isxdigit((unsigned char)p[0]) || !isxdigit((unsigned char)p[1])) return false;
        groups++;
        p += 2;
        if (*p == ':' || *p == '-') p++;
        else if (*p != 0) return false;
    }
    return groups == 6;
}

hval hpbi_filter_var(hval val, hval filterv, hval optsv) {
    (void)optsv;
    int f = filterv.tag == HV_NULL ? 516 : (int)hp_val_to_int(filterv);
    hstr *s = hp_std_as_str(val);
    switch (f) {
    case 257: { /* FILTER_VALIDATE_INT */
        if (val.tag == HV_INT) return val;
        if (val.tag == HV_BOOL) RETB(false);
        const char *p = s->data;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) RETB(false);
        char *end = NULL;
        long long n = strtoll(p, &end, 10);
        if (end == p) RETB(false);
        while (*end && isspace((unsigned char)*end)) end++;
        if (*end != 0) RETB(false);
        RETI((int64_t)n);
    }
    case 258: { /* FILTER_VALIDATE_BOOLEAN */
        if (val.tag == HV_BOOL) return val;
        char low[32];
        size_t l = s->len < 31 ? s->len : 31;
        for (size_t i = 0; i < l; i++) low[i] = (char)tolower((unsigned char)s->data[i]);
        low[l] = 0;
        if (!strcmp(low, "1") || !strcmp(low, "true") || !strcmp(low, "on") || !strcmp(low, "yes")) RETB(true);
        if (!strcmp(low, "0") || !strcmp(low, "false") || !strcmp(low, "off") || !strcmp(low, "no") || !strcmp(low, "")) RETB(false);
        return hp_null;
    }
    case 259: { /* FILTER_VALIDATE_FLOAT */
        if (val.tag == HV_FLOAT) return val;
        if (val.tag == HV_INT) RETF((double)val.u.i);
        const char *p = s->data;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) RETB(false);
        char *end = NULL;
        double d = strtod(p, &end);
        if (end == p) RETB(false);
        while (*end && isspace((unsigned char)*end)) end++;
        if (*end != 0) RETB(false);
        RETF(d);
    }
    case 273: /* FILTER_VALIDATE_URL */
        if (hp_is_valid_url(s->data)) RETS(hp_str_copy(s));
        RETB(false);
    case 274: /* FILTER_VALIDATE_EMAIL */
        if (hp_is_valid_email(s->data)) RETS(hp_str_copy(s));
        RETB(false);
    case 275: /* FILTER_VALIDATE_IP */
        if (hp_is_valid_ip(s->data)) RETS(hp_str_copy(s));
        RETB(false);
    case 276: /* FILTER_VALIDATE_MAC */
        if (hp_is_valid_mac(s->data)) RETS(hp_str_copy(s));
        RETB(false);
    case 517: { /* FILTER_SANITIZE_EMAIL */
        Buf b; buf_init(&b);
        for (size_t i = 0; i < s->len; i++) {
            char c = s->data[i];
            if (isalnum((unsigned char)c) || strchr("!#$%&'*+-=?^_`{|}~@.[]", c)) buf_putc(&b, c);
        }
        RETS(hp_str_take_buf(&b));
    }
    case 518: { /* FILTER_SANITIZE_URL */
        Buf b; buf_init(&b);
        for (size_t i = 0; i < s->len; i++) {
            unsigned char c = (unsigned char)s->data[i];
            if (c > 32 && c < 127 && !strchr("\"'<>\\^`{|}", (char)c)) buf_putc(&b, (char)c);
        }
        RETS(hp_str_take_buf(&b));
    }
    case 519: { /* FILTER_SANITIZE_NUMBER_INT */
        Buf b; buf_init(&b);
        for (size_t i = 0; i < s->len; i++) {
            char c = s->data[i];
            if (isdigit((unsigned char)c) || c == '+' || c == '-') buf_putc(&b, c);
        }
        RETS(hp_str_take_buf(&b));
    }
    case 520: { /* FILTER_SANITIZE_NUMBER_FLOAT */
        Buf b; buf_init(&b);
        for (size_t i = 0; i < s->len; i++) {
            char c = s->data[i];
            if (isdigit((unsigned char)c) || c == '+' || c == '-' || c == '.' || c == 'e' || c == 'E') buf_putc(&b, c);
        }
        RETS(hp_str_take_buf(&b));
    }
    case 515: /* FILTER_SANITIZE_SPECIAL_CHARS */
    case 522: /* FILTER_SANITIZE_FULL_SPECIAL_CHARS */
        return hpbi_htmlspecialchars(val);
    default:
        RETS(hp_str_copy(s));
    }
}

hval hpbi_filter_var_array(hval arrv, hval defsv) {
    if (arrv.tag != HV_ARR || defsv.tag != HV_ARR) RETB(false);
    harr *out = hp_arr_new();
    harr *defs = defsv.u.a;
    for (size_t i = 0; i < defs->len; i++) {
        hval k = defs->is_map ? defs->keys[i] : hp_of_int((int64_t)i);
        hval v = hp_arr_has(arrv.u.a, k) ? hp_arr_get(arrv.u.a, k) : hp_null;
        hp_arr_set(out, k, hpbi_filter_var(v, defs->vals[i], hp_null));
    }
    return hp_of_arr(out);
}

hval hpbi_filter_list(void) {
    static const char *names[] = {
        "int", "boolean", "float", "validate_url", "validate_email", "validate_ip",
        "validate_mac", "string", "stripped", "encoded", "special_chars",
        "full_special_chars", "unsafe_raw", "email", "url", "number_int", "number_float",
    };
    harr *a = hp_arr_new();
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        hp_arr_push_take(a, hp_of_str(hp_str_cstr(names[i])));
    }
    return hp_of_arr(a);
}

hval hpbi_filter_id(hval namev) {
    hstr *n = hp_std_as_str(namev);
    if (!strcmp(n->data, "int")) RETI(257);
    if (!strcmp(n->data, "boolean")) RETI(258);
    if (!strcmp(n->data, "float")) RETI(259);
    if (!strcmp(n->data, "validate_url")) RETI(273);
    if (!strcmp(n->data, "validate_email")) RETI(274);
    if (!strcmp(n->data, "validate_ip")) RETI(275);
    if (!strcmp(n->data, "validate_mac")) RETI(276);
    if (!strcmp(n->data, "special_chars")) RETI(515);
    if (!strcmp(n->data, "full_special_chars")) RETI(522);
    if (!strcmp(n->data, "unsafe_raw")) RETI(516);
    if (!strcmp(n->data, "email")) RETI(517);
    if (!strcmp(n->data, "url")) RETI(518);
    if (!strcmp(n->data, "number_int")) RETI(519);
    if (!strcmp(n->data, "number_float")) RETI(520);
    RETB(false);
}

hval hpbi_filter_has_var(hval typev, hval namev) { (void)typev; (void)namev; RETB(false); }
hval hpbi_filter_input(hval typev, hval namev, hval fltv) { (void)typev; (void)namev; (void)fltv; return hp_null; }
hval hpbi_filter_input_array(hval typev, hval defsv) { (void)typev; (void)defsv; return hp_null; }

/* =====================================================================
 * 6. hash (12/12) + built-in SHA-384 / SHA-512
 * ===================================================================== */
static const uint64_t HP_SHA512_K[80] = {
    0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
    0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
    0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
    0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
};
static inline uint64_t hp_rotr64(uint64_t x, int n) { return (x >> n) | (x << (64 - n)); }

static void hp_sha512_digest(const unsigned char *msg, size_t len, unsigned char out[64], bool is384) {
    uint64_t h[8] = {
        is384 ? 0xcbbb9d5dc1059ed8ULL : 0x6a09e667f3bcc908ULL,
        is384 ? 0x629a292a367cd507ULL : 0xbb67ae8584caa73bULL,
        is384 ? 0x9159015a3070dd17ULL : 0x3c6ef372fe94f82bULL,
        is384 ? 0x152fecd8f70e5939ULL : 0xa54ff53a5f1d36f1ULL,
        is384 ? 0x67332667ffc00b31ULL : 0x510e527fade682d1ULL,
        is384 ? 0x8eb44a8768581511ULL : 0x9b05688c2b3e6c1fULL,
        is384 ? 0xdb0c2e0d64f98fa7ULL : 0x1f83d9abfb41bd6bULL,
        is384 ? 0x47b5481dbefa4fa4ULL : 0x5be0cd19137e2179ULL
    };
    size_t rem = len % 128;
    size_t pad_len = len + 1 + ((rem <= 111) ? (111 - rem) : (239 - rem)) + 16;
    unsigned char *buf = calloc(1, pad_len);
    if (len) memcpy(buf, msg, len);
    buf[len] = 0x80;
    uint64_t bits = (uint64_t)len * 8ULL;
    for (int i = 0; i < 8; i++) buf[pad_len - 1 - i] = (unsigned char)((bits >> (i * 8)) & 0xFF);
    for (size_t off = 0; off < pad_len; off += 128) {
        uint64_t w[80];
        for (int i = 0; i < 16; i++) {
            const unsigned char *p = buf + off + i * 8;
            w[i] = ((uint64_t)p[0] << 56) | ((uint64_t)p[1] << 48) | ((uint64_t)p[2] << 40) | ((uint64_t)p[3] << 32)
                 | ((uint64_t)p[4] << 24) | ((uint64_t)p[5] << 16) | ((uint64_t)p[6] << 8)  |  (uint64_t)p[7];
        }
        for (int i = 16; i < 80; i++) {
            uint64_t s0 = hp_rotr64(w[i-15], 1) ^ hp_rotr64(w[i-15], 8) ^ (w[i-15] >> 7);
            uint64_t s1 = hp_rotr64(w[i-2], 19) ^ hp_rotr64(w[i-2], 61) ^ (w[i-2] >> 6);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint64_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], hh=h[7];
        for (int i = 0; i < 80; i++) {
            uint64_t S1 = hp_rotr64(e, 14) ^ hp_rotr64(e, 18) ^ hp_rotr64(e, 41);
            uint64_t ch = (e & f) ^ ((~e) & g);
            uint64_t t1 = hh + S1 + ch + HP_SHA512_K[i] + w[i];
            uint64_t S0 = hp_rotr64(a, 28) ^ hp_rotr64(a, 34) ^ hp_rotr64(a, 39);
            uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint64_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    free(buf);
    int words = is384 ? 6 : 8;
    for (int i = 0; i < words; i++) {
        for (int j = 0; j < 8; j++) out[i * 8 + j] = (unsigned char)((h[i] >> ((7 - j) * 8)) & 0xFF);
    }
}

static size_t hp_digest_raw(const char *algo, const unsigned char *data, size_t len, unsigned char out[64]) {
    if (!strcmp(algo, "md5"))    { hp_md5_digest(data, len, out); return 16; }
    if (!strcmp(algo, "sha1"))   { hp_sha1_digest(data, len, out); return 20; }
    if (!strcmp(algo, "sha256")) { hp_sha256_digest(data, len, out); return 32; }
    if (!strcmp(algo, "sha384")) { hp_sha512_digest(data, len, out, true); return 48; }
    if (!strcmp(algo, "sha512")) { hp_sha512_digest(data, len, out, false); return 64; }
    return 0;
}

static size_t hp_hmac_raw(const char *algo, const unsigned char *key, size_t klen,
                          const unsigned char *msg, size_t mlen, unsigned char out[64]) {
    size_t bs = (!strcmp(algo, "sha384") || !strcmp(algo, "sha512")) ? 128 : 64;
    unsigned char kblk[128];
    memset(kblk, 0, sizeof kblk);
    if (klen > bs) {
        size_t dl = hp_digest_raw(algo, key, klen, kblk);
        if (dl == 0) return 0;
    } else if (klen > 0) {
        memcpy(kblk, key, klen);
    }
    unsigned char *inbuf = malloc(bs + mlen);
    for (size_t i = 0; i < bs; i++) inbuf[i] = kblk[i] ^ 0x36;
    if (mlen) memcpy(inbuf + bs, msg, mlen);
    unsigned char ih[64];
    size_t dlen = hp_digest_raw(algo, inbuf, bs + mlen, ih);
    free(inbuf);
    if (dlen == 0) return 0;
    unsigned char obuf[192];
    for (size_t i = 0; i < bs; i++) obuf[i] = kblk[i] ^ 0x5c;
    memcpy(obuf + bs, ih, dlen);
    return hp_digest_raw(algo, obuf, bs + dlen, out);
}

typedef struct {
    char algo[16];
    Buf data;
    bool hmac;
    Buf key;
    bool active;
} HpHashCtx;
#define HP_MAX_HASH_CTX 64
static HpHashCtx g_hash_ctxs[HP_MAX_HASH_CTX];

hval hpbi_hash_algos(void) {
    static const char *algos[] = { "md5", "sha1", "sha256", "sha384", "sha512", "crc32" };
    harr *a = hp_arr_new();
    for (size_t i = 0; i < sizeof algos / sizeof algos[0]; i++)
        hp_arr_push_take(a, hp_of_str(hp_str_cstr(algos[i])));
    return hp_of_arr(a);
}

hval hpbi_hash_hmac_algos(void) {
    static const char *algos[] = { "md5", "sha1", "sha256", "sha384", "sha512" };
    harr *a = hp_arr_new();
    for (size_t i = 0; i < sizeof algos / sizeof algos[0]; i++)
        hp_arr_push_take(a, hp_of_str(hp_str_cstr(algos[i])));
    return hp_of_arr(a);
}

hval hpbi_hash_init(hval algov, hval flagsv, hval keyv) {
    hstr *a = hp_std_as_str(algov);
    for (int i = 1; i < HP_MAX_HASH_CTX; i++) {
        if (!g_hash_ctxs[i].active) {
            HpHashCtx *c = &g_hash_ctxs[i];
            c->active = true;
            snprintf(c->algo, sizeof c->algo, "%s", a->data);
            buf_init(&c->data);
            buf_init(&c->key);
            c->hmac = (hp_val_to_int(flagsv) & 1) != 0;
            if (c->hmac && keyv.tag == HV_STR) buf_write(&c->key, keyv.u.s->data, keyv.u.s->len);
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_hash_update(hval ctxv, hval datav) {
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_HASH_CTX || !g_hash_ctxs[id].active) RETB(false);
    hstr *d = hp_std_as_str(datav);
    hbuf_write(&g_hash_ctxs[id].data, d->data, d->len);
    RETB(true);
}

hval hpbi_hash_update_file(hval ctxv, hval pathv) {
    hstr *p = hp_std_as_str(pathv);
    FILE *f = fopen(p->data, "rb");
    if (!f) RETB(false);
    unsigned char tmp[4096];
    size_t nr;
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_HASH_CTX || !g_hash_ctxs[id].active) { fclose(f); RETB(false); }
    while ((nr = fread(tmp, 1, sizeof tmp, f)) > 0) hbuf_write(&g_hash_ctxs[id].data, (const char *)tmp, nr);
    fclose(f);
    RETB(true);
}

hval hpbi_hash_update_stream(hval ctxv, hval fhv, hval lenv) {
    FILE *f = hp_file_lookup(fhv, NULL);
    int64_t id = hp_val_to_int(ctxv);
    if (!f || id <= 0 || id >= HP_MAX_HASH_CTX || !g_hash_ctxs[id].active) RETI(0);
    int64_t rem = lenv.tag == HV_NULL ? -1 : hp_val_to_int(lenv);
    unsigned char tmp[4096];
    int64_t total = 0;
    while (rem != 0) {
        size_t want = (rem > 0 && (size_t)rem < sizeof tmp) ? (size_t)rem : sizeof tmp;
        size_t nr = fread(tmp, 1, want, f);
        if (nr == 0) break;
        hbuf_write(&g_hash_ctxs[id].data, (const char *)tmp, nr);
        total += (int64_t)nr;
        if (rem > 0) rem -= (int64_t)nr;
    }
    RETI(total);
}

hval hpbi_hash_copy(hval ctxv) {
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_HASH_CTX || !g_hash_ctxs[id].active) RETB(false);
    for (int i = 1; i < HP_MAX_HASH_CTX; i++) {
        if (!g_hash_ctxs[i].active) {
            HpHashCtx *src = &g_hash_ctxs[id], *dst = &g_hash_ctxs[i];
            dst->active = true;
            strcpy(dst->algo, src->algo);
            dst->hmac = src->hmac;
            buf_init(&dst->data);
            buf_init(&dst->key);
            if (src->data.len) hbuf_write(&dst->data, src->data.data, src->data.len);
            if (src->key.len) hbuf_write(&dst->key, src->key.data, src->key.len);
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_hash_final(hval ctxv, hval rawv) {
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_HASH_CTX || !g_hash_ctxs[id].active) RETS(hp_str_lit(""));
    HpHashCtx *c = &g_hash_ctxs[id];
    unsigned char out[64];
    size_t dlen = c->hmac
        ? hp_hmac_raw(c->algo, (const unsigned char *)(c->key.data ? c->key.data : ""), c->key.len,
                      (const unsigned char *)(c->data.data ? c->data.data : ""), c->data.len, out)
        : hp_digest_raw(c->algo, (const unsigned char *)(c->data.data ? c->data.data : ""), c->data.len, out);
    buf_free(&c->data);
    buf_free(&c->key);
    c->active = false;
    if (dlen == 0) RETS(hp_str_lit(""));
    if (hp_val_to_bool(rawv)) RETS(hp_str_new((const char *)out, dlen));
    RETS(hp_bytes_to_hex(out, dlen));
}

hval hpbi_hash_file(hval algov, hval pathv, hval rawv) {
    hval ctx = hpbi_hash_init(algov, hp_of_int(0), hp_null);
    if (ctx.tag != HV_INT) RETB(false);
    if (!hp_val_to_bool(hpbi_hash_update_file(ctx, pathv))) {
        hpbi_hash_final(ctx, hp_of_bool(true));
        RETB(false);
    }
    return hpbi_hash_final(ctx, rawv);
}

hval hpbi_hash_hmac_file(hval algov, hval pathv, hval keyv, hval rawv) {
    hval ctx = hpbi_hash_init(algov, hp_of_int(1), keyv);
    if (ctx.tag != HV_INT) RETB(false);
    if (!hp_val_to_bool(hpbi_hash_update_file(ctx, pathv))) {
        hpbi_hash_final(ctx, hp_of_bool(true));
        RETB(false);
    }
    return hpbi_hash_final(ctx, rawv);
}

hval hpbi_hash_pbkdf2(hval algov, hval pwv, hval saltv, hval iterv, hval lenv, hval binv) {
    hstr *algo = hp_std_as_str(algov);
    hstr *pw = hp_std_as_str(pwv);
    hstr *salt = hp_std_as_str(saltv);
    int64_t iters = hp_val_to_int(iterv);
    int64_t want = lenv.tag == HV_NULL ? 0 : hp_val_to_int(lenv);
    bool bin = hp_val_to_bool(binv);
    if (iters < 1) RETB(false);
    unsigned char test[64];
    size_t dlen = hp_digest_raw(algo->data, (const unsigned char *)"", 0, test);
    if (dlen == 0) RETB(false);
    if (want <= 0) want = bin ? (int64_t)dlen : (int64_t)(dlen * 2);
    size_t dk_bytes = bin ? (size_t)want : (size_t)((want + 1) / 2);
    Buf out; buf_init(&out);
    uint32_t blk = 1;
    while (out.len < dk_bytes) {
        unsigned char *sb = malloc(salt->len + 4);
        if (salt->len) memcpy(sb, salt->data, salt->len);
        sb[salt->len]   = (unsigned char)((blk >> 24) & 0xFF);
        sb[salt->len+1] = (unsigned char)((blk >> 16) & 0xFF);
        sb[salt->len+2] = (unsigned char)((blk >> 8) & 0xFF);
        sb[salt->len+3] = (unsigned char)(blk & 0xFF);
        unsigned char u[64], t[64];
        hp_hmac_raw(algo->data, (const unsigned char *)pw->data, pw->len, sb, salt->len + 4, u);
        free(sb);
        memcpy(t, u, dlen);
        for (int64_t j = 1; j < iters; j++) {
            unsigned char un[64];
            hp_hmac_raw(algo->data, (const unsigned char *)pw->data, pw->len, u, dlen, un);
            memcpy(u, un, dlen);
            for (size_t k = 0; k < dlen; k++) t[k] ^= u[k];
        }
        hbuf_write(&out, (const char *)t, dlen);
        blk++;
    }
    if (bin) {
        hstr *r = hp_str_new(out.data, (size_t)want);
        buf_free(&out);
        RETS(r);
    }
    hstr *hx = hp_bytes_to_hex((const unsigned char *)out.data, dk_bytes);
    buf_free(&out);
    if ((size_t)want < hx->len) {
        hstr *cut = hp_str_new(hx->data, (size_t)want);
        hp_str_free(hx);
        RETS(cut);
    }
    RETS(hx);
}

hval hpbi_hash_hkdf(hval algov, hval ikmv, hval lenv, hval infov, hval saltv) {
    hstr *algo = hp_std_as_str(algov);
    hstr *ikm = hp_std_as_str(ikmv);
    hstr *info = infov.tag == HV_STR ? infov.u.s : hp_str_lit("");
    hstr *salt = saltv.tag == HV_STR ? saltv.u.s : hp_str_lit("");
    unsigned char prk[64];
    size_t dlen = hp_hmac_raw(algo->data, (const unsigned char *)salt->data, salt->len,
                              (const unsigned char *)ikm->data, ikm->len, prk);
    if (dlen == 0) RETB(false);
    int64_t want = lenv.tag == HV_NULL ? (int64_t)dlen : hp_val_to_int(lenv);
    if (want <= 0) want = (int64_t)dlen;
    Buf out; buf_init(&out);
    unsigned char prev[64]; size_t prev_len = 0;
    unsigned char ctr = 1;
    while (out.len < (size_t)want) {
        unsigned char *in = malloc(prev_len + info->len + 1);
        if (prev_len) memcpy(in, prev, prev_len);
        if (info->len) memcpy(in + prev_len, info->data, info->len);
        in[prev_len + info->len] = ctr++;
        hp_hmac_raw(algo->data, prk, dlen, in, prev_len + info->len + 1, prev);
        free(in);
        prev_len = dlen;
        hbuf_write(&out, (const char *)prev, dlen);
    }
    hstr *r = hp_str_new(out.data, (size_t)want);
    buf_free(&out);
    RETS(r);
}

hval hpbi_md5_file(hval pathv, hval rawv)  { return hpbi_hash_file(hp_of_str(hp_str_lit("md5")), pathv, rawv); }
hval hpbi_sha1_file(hval pathv, hval rawv) { return hpbi_hash_file(hp_of_str(hp_str_lit("sha1")), pathv, rawv); }

/* =====================================================================
 * 7. standard: Strings, Math, Arrays, Types, Net & Binary
 * ===================================================================== */
hval hpbi_htmlspecialchars_decode(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        if (s->data[i] == '&') {
            if (!strncmp(s->data + i, "&amp;", 5))  { buf_putc(&b, '&'); i += 4; continue; }
            if (!strncmp(s->data + i, "&lt;", 4))   { buf_putc(&b, '<'); i += 3; continue; }
            if (!strncmp(s->data + i, "&gt;", 4))   { buf_putc(&b, '>'); i += 3; continue; }
            if (!strncmp(s->data + i, "&quot;", 6)) { buf_putc(&b, '"'); i += 5; continue; }
            if (!strncmp(s->data + i, "&#039;", 6)) { buf_putc(&b, '\''); i += 5; continue; }
            if (!strncmp(s->data + i, "&#39;", 5))  { buf_putc(&b, '\''); i += 4; continue; }
            if (!strncmp(s->data + i, "&apos;", 6)) { buf_putc(&b, '\''); i += 5; continue; }
        }
        buf_putc(&b, s->data[i]);
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_addslashes(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        if (c == '\'' || c == '"' || c == '\\') buf_putc(&b, '\\');
        if (c == '\0') { buf_puts(&b, "\\0"); continue; }
        buf_putc(&b, c);
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_stripslashes(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        if (s->data[i] == '\\' && i + 1 < s->len) {
            i++;
            if (s->data[i] == '0') buf_putc(&b, '\0');
            else buf_putc(&b, s->data[i]);
        } else {
            buf_putc(&b, s->data[i]);
        }
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_addcslashes(hval sv, hval chv) {
    hstr *s = hp_std_as_str(sv), *cs = hp_std_as_str(chv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        if (memchr(cs->data, c, cs->len)) buf_putc(&b, '\\');
        buf_putc(&b, c);
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_stripcslashes(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        if (s->data[i] == '\\' && i + 1 < s->len) {
            char e = s->data[++i];
            switch (e) {
            case 'n': buf_putc(&b, '\n'); break;
            case 'r': buf_putc(&b, '\r'); break;
            case 't': buf_putc(&b, '\t'); break;
            case 'a': buf_putc(&b, '\a'); break;
            case 'b': buf_putc(&b, '\b'); break;
            case 'f': buf_putc(&b, '\f'); break;
            case 'v': buf_putc(&b, '\v'); break;
            case '0': buf_putc(&b, '\0'); break;
            default: buf_putc(&b, e); break;
            }
        } else buf_putc(&b, s->data[i]);
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_quotemeta(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        if (strchr(".\\+*?[^]($)", c)) buf_putc(&b, '\\');
        buf_putc(&b, c);
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_str_rot13(hval sv) {
    hstr *s = hp_std_as_str(sv);
    hstr *r = hp_str_copy(s);
    for (size_t i = 0; i < r->len; i++) {
        char c = r->data[i];
        if (c >= 'a' && c <= 'z') r->data[i] = (char)('a' + (c - 'a' + 13) % 26);
        else if (c >= 'A' && c <= 'Z') r->data[i] = (char)('A' + (c - 'A' + 13) % 26);
    }
    RETS(r);
}

hval hpbi_strspn(hval sv, hval chv, hval offv) {
    hstr *s = hp_std_as_str(sv), *cs = hp_std_as_str(chv);
    size_t off = offv.tag == HV_NULL ? 0 : (size_t)hp_val_to_int(offv);
    if (off >= s->len) RETI(0);
    size_t n = 0;
    while (off + n < s->len && memchr(cs->data, s->data[off + n], cs->len)) n++;
    RETI((int64_t)n);
}

hval hpbi_strcspn(hval sv, hval chv, hval offv) {
    hstr *s = hp_std_as_str(sv), *cs = hp_std_as_str(chv);
    size_t off = offv.tag == HV_NULL ? 0 : (size_t)hp_val_to_int(offv);
    if (off >= s->len) RETI(0);
    size_t n = 0;
    while (off + n < s->len && !memchr(cs->data, s->data[off + n], cs->len)) n++;
    RETI((int64_t)n);
}

hval hpbi_strpbrk(hval hv, hval chv) {
    hstr *h = hp_std_as_str(hv), *cs = hp_std_as_str(chv);
    for (size_t i = 0; i < h->len; i++) {
        if (memchr(cs->data, h->data[i], cs->len)) RETS(hp_str_new(h->data + i, h->len - i));
    }
    RETB(false);
}

hval hpbi_strrchr(hval hv, hval nv) {
    hstr *h = hp_std_as_str(hv), *n = hp_std_as_str(nv);
    if (n->len == 0) RETB(false);
    char target = n->data[0];
    for (size_t i = h->len; i > 0; i--) {
        if (h->data[i - 1] == target) RETS(hp_str_new(h->data + i - 1, h->len - (i - 1)));
    }
    RETB(false);
}

static _Thread_local char *g_strtok_buf = NULL;
static _Thread_local size_t g_strtok_pos = 0;
static _Thread_local size_t g_strtok_len = 0;

hval hpbi_strtok(hval a, hval b) {
    const char *delims;
    if (b.tag != HV_NULL) {
        hstr *s = hp_std_as_str(a);
        free(g_strtok_buf);
        g_strtok_buf = malloc(s->len + 1);
        memcpy(g_strtok_buf, s->data, s->len + 1);
        g_strtok_pos = 0;
        g_strtok_len = s->len;
        delims = hp_std_as_str(b)->data;
    } else {
        delims = hp_std_as_str(a)->data;
    }
    if (!g_strtok_buf) RETB(false);
    while (g_strtok_pos < g_strtok_len && strchr(delims, g_strtok_buf[g_strtok_pos])) g_strtok_pos++;
    if (g_strtok_pos >= g_strtok_len) RETB(false);
    size_t st = g_strtok_pos;
    while (g_strtok_pos < g_strtok_len && !strchr(delims, g_strtok_buf[g_strtok_pos])) g_strtok_pos++;
    RETS(hp_str_new(g_strtok_buf + st, g_strtok_pos - st));
}

hval hpbi_substr_compare(hval mainv, hval strv, hval offv, hval lenv, hval ci) {
    hstr *m = hp_std_as_str(mainv), *s = hp_std_as_str(strv);
    int64_t off = hp_val_to_int(offv);
    if (off < 0) off = (int64_t)m->len + off;
    if (off < 0) off = 0;
    if ((size_t)off >= m->len) RETI(-1);
    size_t avail = m->len - (size_t)off;
    size_t n = lenv.tag == HV_NULL ? avail : (size_t)hp_val_to_int(lenv);
    if (n > avail) n = avail;
    bool fold = hp_val_to_bool(ci);
    size_t cmp = n < s->len ? n : s->len;
    for (size_t i = 0; i < cmp; i++) {
        unsigned char a = (unsigned char)m->data[(size_t)off + i];
        unsigned char b = (unsigned char)s->data[i];
        if (fold) { a = (unsigned char)tolower(a); b = (unsigned char)tolower(b); }
        if (a != b) RETI((int64_t)a - (int64_t)b);
    }
    RETI((int64_t)n - (int64_t)s->len);
}

static int hp_natcmp_impl(const char *a, const char *b, bool fold) {
    size_t i = 0, j = 0;
    while (a[i] && b[j]) {
        if (isdigit((unsigned char)a[i]) && isdigit((unsigned char)b[j])) {
            while (a[i] == '0') i++;
            while (b[j] == '0') j++;
            size_t ai = i, bi = j;
            while (isdigit((unsigned char)a[ai])) ai++;
            while (isdigit((unsigned char)b[bi])) bi++;
            if ((ai - i) != (bi - j)) return (ai - i) < (bi - j) ? -1 : 1;
            int d = strncmp(a + i, b + j, ai - i);
            if (d != 0) return d;
            i = ai; j = bi;
            continue;
        }
        unsigned char ca = (unsigned char)a[i++], cb = (unsigned char)b[j++];
        if (fold) { ca = (unsigned char)tolower(ca); cb = (unsigned char)tolower(cb); }
        if (ca != cb) return (int)ca - (int)cb;
    }
    return (int)(unsigned char)a[i] - (int)(unsigned char)b[j];
}

hval hpbi_strnatcmp(hval a, hval b)     { RETI(hp_natcmp_impl(hp_std_as_str(a)->data, hp_std_as_str(b)->data, false)); }
hval hpbi_strnatcasecmp(hval a, hval b) { RETI(hp_natcmp_impl(hp_std_as_str(a)->data, hp_std_as_str(b)->data, true)); }
hval hpbi_strcoll(hval a, hval b)       { RETI(strcoll(hp_std_as_str(a)->data, hp_std_as_str(b)->data)); }

hval hpbi_count_chars(hval sv, hval modev) {
    hstr *s = hp_std_as_str(sv);
    int mode = modev.tag == HV_NULL ? 0 : (int)hp_val_to_int(modev);
    int freq[256] = {0};
    for (size_t i = 0; i < s->len; i++) freq[(unsigned char)s->data[i]]++;
    if (mode == 3 || mode == 4) {
        Buf b; buf_init(&b);
        for (int i = 0; i < 256; i++) {
            if ((mode == 3 && freq[i] > 0) || (mode == 4 && freq[i] == 0)) buf_putc(&b, (char)i);
        }
        RETS(hp_str_take_buf(&b));
    }
    harr *a = hp_arr_new();
    for (int i = 0; i < 256; i++) {
        if (mode == 0 || (mode == 1 && freq[i] > 0) || (mode == 2 && freq[i] == 0))
            hp_arr_set(a, hp_of_int(i), hp_of_int(freq[i]));
    }
    return hp_of_arr(a);
}

hval hpbi_soundex(hval sv) {
    static const char tbl[26] = "01230120022455012623010202";
    hstr *s = hp_std_as_str(sv);
    char out[5] = "0000";
    size_t i = 0;
    while (i < s->len && !isalpha((unsigned char)s->data[i])) i++;
    if (i >= s->len) RETS(hp_str_lit(""));
    char first = (char)toupper((unsigned char)s->data[i++]);
    out[0] = first;
    char prev = tbl[first - 'A'];
    int oi = 1;
    while (i < s->len && oi < 4) {
        if (isalpha((unsigned char)s->data[i])) {
            char code = tbl[toupper((unsigned char)s->data[i]) - 'A'];
            if (code != '0' && code != prev) out[oi++] = code;
            prev = code;
        }
        i++;
    }
    RETS(hp_str_new(out, 4));
}

hval hpbi_metaphone(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        char c = (char)toupper((unsigned char)s->data[i]);
        if (!isalpha((unsigned char)c)) continue;
        if (b.len > 0 && strchr("AEIOU", c)) continue;
        if (c == 'C' && i + 1 < s->len && strchr("EIY", toupper((unsigned char)s->data[i + 1]))) c = 'S';
        else if (c == 'P' && i + 1 < s->len && toupper((unsigned char)s->data[i + 1]) == 'H') { c = 'F'; i++; }
        else if (c == 'Q') c = 'K';
        else if (c == 'Z') c = 'S';
        if (b.len == 0 || b.data[b.len - 1] != c) buf_putc(&b, c);
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_utf8_encode(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        unsigned char c = (unsigned char)s->data[i];
        if (c < 0x80) buf_putc(&b, (char)c);
        else { buf_putc(&b, (char)(0xC0 | (c >> 6))); buf_putc(&b, (char)(0x80 | (c & 0x3F))); }
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_utf8_decode(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        unsigned char c = (unsigned char)s->data[i];
        if (c < 0x80) buf_putc(&b, (char)c);
        else if ((c & 0xE0) == 0xC0 && i + 1 < s->len) {
            unsigned cp = ((c & 0x1F) << 6) | ((unsigned char)s->data[++i] & 0x3F);
            buf_putc(&b, cp <= 0xFF ? (char)cp : '?');
        } else buf_putc(&b, '?');
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_quoted_printable_encode(hval sv) {
    static const char hx[] = "0123456789ABCDEF";
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    int col = 0;
    for (size_t i = 0; i < s->len; i++) {
        unsigned char c = (unsigned char)s->data[i];
        if (c == '\r' && i + 1 < s->len && s->data[i + 1] == '\n') {
            buf_puts(&b, "\r\n"); col = 0; i++; continue;
        }
        bool plain = (c >= 33 && c <= 60) || (c >= 62 && c <= 126) || c == ' ' || c == '\t';
        if (plain && col < 75) { buf_putc(&b, (char)c); col++; }
        else {
            if (col >= 73) { buf_puts(&b, "=\r\n"); col = 0; }
            buf_putc(&b, '='); buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 0xF]); col += 3;
        }
    }
    RETS(hp_str_take_buf(&b));
}

static int hp_hx_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

hval hpbi_quoted_printable_decode(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        if (s->data[i] == '=' && i + 2 < s->len) {
            if (s->data[i + 1] == '\r' && s->data[i + 2] == '\n') { i += 2; continue; }
            int h = hp_hx_val(s->data[i + 1]), l = hp_hx_val(s->data[i + 2]);
            if (h >= 0 && l >= 0) { buf_putc(&b, (char)((h << 4) | l)); i += 2; continue; }
        }
        if (s->data[i] == '=' && i + 1 < s->len && s->data[i + 1] == '\n') { i++; continue; }
        buf_putc(&b, s->data[i]);
    }
    RETS(hp_str_take_buf(&b));
}

static inline char hp_uu_enc(int v) { return v == 0 ? '`' : (char)(v + 32); }
static inline int  hp_uu_dec(char c) { return c == '`' ? 0 : (((unsigned char)c - 32) & 0x3F); }

hval hpbi_convert_uuencode(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    size_t pos = 0;
    while (pos < s->len) {
        size_t chunk = s->len - pos;
        if (chunk > 45) chunk = 45;
        buf_putc(&b, hp_uu_enc((int)chunk));
        for (size_t i = 0; i < chunk; i += 3) {
            unsigned char b0 = (unsigned char)s->data[pos + i];
            unsigned char b1 = (i + 1 < chunk) ? (unsigned char)s->data[pos + i + 1] : 0;
            unsigned char b2 = (i + 2 < chunk) ? (unsigned char)s->data[pos + i + 2] : 0;
            buf_putc(&b, hp_uu_enc(b0 >> 2));
            buf_putc(&b, hp_uu_enc(((b0 & 0x03) << 4) | (b1 >> 4)));
            buf_putc(&b, hp_uu_enc(((b1 & 0x0F) << 2) | (b2 >> 6)));
            buf_putc(&b, hp_uu_enc(b2 & 0x3F));
        }
        buf_putc(&b, '\n');
        pos += chunk;
    }
    buf_puts(&b, "`\n");
    RETS(hp_str_take_buf(&b));
}

hval hpbi_convert_uudecode(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    size_t pos = 0;
    while (pos < s->len) {
        int n = hp_uu_dec(s->data[pos++]);
        if (n <= 0) break;
        int written = 0;
        while (written < n && pos + 3 < s->len) {
            int c0 = hp_uu_dec(s->data[pos++]), c1 = hp_uu_dec(s->data[pos++]);
            int c2 = hp_uu_dec(s->data[pos++]), c3 = hp_uu_dec(s->data[pos++]);
            if (written++ < n) buf_putc(&b, (char)((c0 << 2) | (c1 >> 4)));
            if (written++ < n) buf_putc(&b, (char)(((c1 & 0x0F) << 4) | (c2 >> 2)));
            if (written++ < n) buf_putc(&b, (char)(((c2 & 0x03) << 6) | c3));
        }
        while (pos < s->len && s->data[pos] != '\n') pos++;
        if (pos < s->len) pos++;
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_escapeshellarg(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    buf_putc(&b, '\'');
    for (size_t i = 0; i < s->len; i++) {
        if (s->data[i] == '\'') buf_puts(&b, "'\\''");
        else buf_putc(&b, s->data[i]);
    }
    buf_putc(&b, '\'');
    RETS(hp_str_take_buf(&b));
}

hval hpbi_escapeshellcmd(hval sv) {
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        if (strchr("#&;`|*?~<>^()[]{}$\\", c)) buf_putc(&b, '\\');
        buf_putc(&b, c);
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_vprintf(hval fmt, hval args) {
    return hpbi_printf(fmt, args);
}

/* Math */
hval hpbi_sinh(hval v)  { RETF(sinh(hp_val_to_float(v))); }
hval hpbi_cosh(hval v)  { RETF(cosh(hp_val_to_float(v))); }
hval hpbi_tanh(hval v)  { RETF(tanh(hp_val_to_float(v))); }
hval hpbi_asinh(hval v) { RETF(asinh(hp_val_to_float(v))); }
hval hpbi_acosh(hval v) { RETF(acosh(hp_val_to_float(v))); }
hval hpbi_atanh(hval v) { RETF(atanh(hp_val_to_float(v))); }
hval hpbi_expm1(hval v) { RETF(expm1(hp_val_to_float(v))); }
hval hpbi_log1p(hval v) { RETF(log1p(hp_val_to_float(v))); }
hval hpbi_fpow(hval a, hval b) { RETF(pow(hp_val_to_float(a), hp_val_to_float(b))); }

hval hpbi_gettimeofday(hval as_float) {
#if !defined(_WIN32)
    struct timeval tv;
    gettimeofday(&tv, NULL);
    if (hp_val_to_bool(as_float)) RETF((double)tv.tv_sec + (double)tv.tv_usec / 1e6);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("sec")), hp_of_int((int64_t)tv.tv_sec));
    hp_arr_set(a, hp_of_str(hp_str_lit("usec")), hp_of_int((int64_t)tv.tv_usec));
    return hp_of_arr(a);
#else
    if (hp_val_to_bool(as_float)) RETF((double)time(NULL));
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("sec")), hp_of_int((int64_t)time(NULL)));
    hp_arr_set(a, hp_of_str(hp_str_lit("usec")), hp_of_int(0));
    return hp_of_arr(a);
#endif
}

/* Arrays & Types */
hval hpbi_array_first(hval av) {
    if (av.tag != HV_ARR || av.u.a->len == 0) return hp_null;
    return av.u.a->vals[0];
}
hval hpbi_array_last(hval av) {
    if (av.tag != HV_ARR || av.u.a->len == 0) return hp_null;
    return av.u.a->vals[av.u.a->len - 1];
}
hval hpbi_key_exists(hval k, hval a) { return hpbi_array_key_exists(k, a); }

static void hp_arr_sort_map_vals(harr *a, bool desc, bool nat, bool fold) {
    if (!a || a->len < 2) return;
    for (size_t i = 0; i < a->len; i++) {
        for (size_t j = i + 1; j < a->len; j++) {
            int cmp = nat
                ? hp_natcmp_impl(hp_val_to_str(a->vals[i])->data, hp_val_to_str(a->vals[j])->data, fold)
                : (int)hp_val_cmp(a->vals[i], a->vals[j]);
            if (desc ? (cmp < 0) : (cmp > 0)) {
                hval tv = a->vals[i]; a->vals[i] = a->vals[j]; a->vals[j] = tv;
                if (a->keys) { hval tk = a->keys[i]; a->keys[i] = a->keys[j]; a->keys[j] = tk; }
            }
        }
    }
    if (a->index) { free(a->index); a->index = NULL; a->icap = 0; }
}

hval hpbi_arsort(hval av)      { if (av.tag == HV_ARR) hp_arr_sort_map_vals(av.u.a, true, false, false); RETB(true); }
hval hpbi_natsort(hval av)     { if (av.tag == HV_ARR) hp_arr_sort_map_vals(av.u.a, false, true, false); RETB(true); }
hval hpbi_natcasesort(hval av) { if (av.tag == HV_ARR) hp_arr_sort_map_vals(av.u.a, false, true, true); RETB(true); }

static void hp_merge_rec_into(harr *dst, harr *src, bool replace) {
    for (size_t i = 0; i < src->len; i++) {
        if (src->is_map) {
            hval k = src->keys[i], v = src->vals[i];
            if (hp_arr_has(dst, k)) {
                hval cur = hp_arr_get(dst, k);
                if (cur.tag == HV_ARR && v.tag == HV_ARR) {
                    harr *sub = hp_arr_clone(cur.u.a);
                    hp_merge_rec_into(sub, v.u.a, replace);
                    hp_arr_set(dst, k, hp_of_arr(sub));
                } else if (replace) {
                    hp_arr_set(dst, k, v);
                } else {
                    harr *sub = hp_arr_new();
                    if (cur.tag == HV_ARR) for (size_t q = 0; q < cur.u.a->len; q++) hp_arr_push(sub, cur.u.a->vals[q]);
                    else hp_arr_push(sub, cur);
                    if (v.tag == HV_ARR) for (size_t q = 0; q < v.u.a->len; q++) hp_arr_push(sub, v.u.a->vals[q]);
                    else hp_arr_push(sub, v);
                    hp_arr_set(dst, k, hp_of_arr(sub));
                }
            } else {
                hp_arr_set(dst, k, v);
            }
        } else {
            if (replace) hp_arr_set(dst, hp_of_int((int64_t)i), src->vals[i]);
            else hp_arr_push(dst, src->vals[i]);
        }
    }
}

hval hpbi_array_merge_recursive(hval a, hval b) {
    harr *out = hp_arr_new();
    if (a.tag == HV_ARR) hp_merge_rec_into(out, a.u.a, false);
    if (b.tag == HV_ARR) hp_merge_rec_into(out, b.u.a, false);
    return hp_of_arr(out);
}
hval hpbi_array_replace_recursive(hval a, hval b) {
    harr *out = hp_arr_new();
    if (a.tag == HV_ARR) hp_merge_rec_into(out, a.u.a, true);
    if (b.tag == HV_ARR) hp_merge_rec_into(out, b.u.a, true);
    return hp_of_arr(out);
}

hval hpbi_is_long(hval v)      { RETB(v.tag == HV_INT); }
hval hpbi_is_double(hval v)    { RETB(v.tag == HV_FLOAT); }
hval hpbi_is_object(hval v)    { RETB(v.tag == HV_OBJ); }
hval hpbi_is_callable(hval v)  { RETB(v.tag == HV_CLO); }
hval hpbi_is_iterable(hval v)  { RETB(v.tag == HV_ARR); }
hval hpbi_is_countable(hval v) { RETB(v.tag == HV_ARR); }
hval hpbi_is_resource(hval v)  { (void)v; RETB(false); }

hval hpbi_version_compare(hval av, hval bv, hval opv) {
    int cmp = hp_natcmp_impl(hp_std_as_str(av)->data, hp_std_as_str(bv)->data, true);
    if (cmp < 0) cmp = -1;
    else if (cmp > 0) cmp = 1;
    if (opv.tag != HV_STR) RETI(cmp);
    const char *op = opv.u.s->data;
    if (!strcmp(op, "<") || !strcmp(op, "lt")) RETB(cmp < 0);
    if (!strcmp(op, "<=") || !strcmp(op, "le")) RETB(cmp <= 0);
    if (!strcmp(op, ">") || !strcmp(op, "gt")) RETB(cmp > 0);
    if (!strcmp(op, ">=") || !strcmp(op, "ge")) RETB(cmp >= 0);
    if (!strcmp(op, "==") || !strcmp(op, "=") || !strcmp(op, "eq")) RETB(cmp == 0);
    if (!strcmp(op, "!=") || !strcmp(op, "<>") || !strcmp(op, "ne")) RETB(cmp != 0);
    return hp_null;
}

hval hpbi_uniqid(hval prefixv, hval morev) {
    hstr *p = prefixv.tag == HV_STR ? prefixv.u.s : hp_str_lit("");
    static uint64_t seq = 0;
    uint64_t now = (uint64_t)time(NULL);
    uint64_t cnt = ++seq;
    char buf[160];
    if (hp_val_to_bool(morev)) {
        snprintf(buf, sizeof buf, "%.*s%08llx%05llx.%08u",
                 (int)p->len, p->data, (unsigned long long)now,
                 (unsigned long long)(cnt & 0xFFFFF), (unsigned)rand());
    } else {
        snprintf(buf, sizeof buf, "%.*s%08llx%05llx",
                 (int)p->len, p->data, (unsigned long long)now,
                 (unsigned long long)(cnt & 0xFFFFF));
    }
    RETS(hp_str_cstr(buf));
}

hval hpbi_ip2long(hval ipv) {
    hstr *s = hp_std_as_str(ipv);
    unsigned a, b, c, d;
    char extra;
    if (sscanf(s->data, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) != 4) RETB(false);
    if (a > 255 || b > 255 || c > 255 || d > 255) RETB(false);
    RETI((int64_t)(((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)c << 8) | (uint32_t)d));
}

hval hpbi_long2ip(hval lv) {
    uint32_t n = (uint32_t)hp_val_to_int(lv);
    char buf[32];
    snprintf(buf, sizeof buf, "%u.%u.%u.%u", (n >> 24) & 255, (n >> 16) & 255, (n >> 8) & 255, n & 255);
    RETS(hp_str_cstr(buf));
}

hval hpbi_inet_pton(hval ipv) {
#if !defined(_WIN32)
    hstr *s = hp_std_as_str(ipv);
    unsigned char buf[16];
    if (inet_pton(AF_INET, s->data, buf) == 1) RETS(hp_str_new((const char *)buf, 4));
    if (inet_pton(AF_INET6, s->data, buf) == 1) RETS(hp_str_new((const char *)buf, 16));
#endif
    RETB(false);
}

hval hpbi_inet_ntop(hval binv) {
#if !defined(_WIN32)
    hstr *s = hp_std_as_str(binv);
    char buf[64];
    if (s->len == 4 && inet_ntop(AF_INET, s->data, buf, sizeof buf)) RETS(hp_str_cstr(buf));
    if (s->len == 16 && inet_ntop(AF_INET6, s->data, buf, sizeof buf)) RETS(hp_str_cstr(buf));
#endif
    RETB(false);
}

hval hpbi_pack(hval fmtv, hval v1, hval v2, hval v3) {
    hstr *f = hp_std_as_str(fmtv);
    hval args[3] = { v1, v2, v3 };
    int ai = 0;
    Buf b; buf_init(&b);
    for (size_t i = 0; i < f->len; i++) {
        char ch = f->data[i];
        int rep = 1;
        if (i + 1 < f->len && isdigit((unsigned char)f->data[i + 1])) {
            rep = 0;
            while (i + 1 < f->len && isdigit((unsigned char)f->data[i + 1]))
                rep = rep * 10 + (f->data[++i] - '0');
        }
        if (ch == 'H' || ch == 'h') {
            hstr *s = ai < 3 ? hp_std_as_str(args[ai++]) : hp_str_lit("");
            for (size_t k = 0; k + 1 < s->len; k += 2) {
                int hi = hp_hx_val(s->data[k]), lo = hp_hx_val(s->data[k + 1]);
                if (hi >= 0 && lo >= 0) buf_putc(&b, (char)(ch == 'H' ? ((hi << 4) | lo) : ((lo << 4) | hi)));
            }
            continue;
        }
        for (int r = 0; r < rep && ai < 3; r++) {
            int64_t n = hp_val_to_int(args[ai++]);
            unsigned char t[8];
            switch (ch) {
            case 'c': case 'C': buf_putc(&b, (char)(n & 0xFF)); break;
            case 'n': t[0]=(n>>8)&0xFF; t[1]=n&0xFF; hbuf_write(&b,(const char*)t,2); break;
            case 'v': t[0]=n&0xFF; t[1]=(n>>8)&0xFF; hbuf_write(&b,(const char*)t,2); break;
            case 'N': t[0]=(n>>24)&0xFF; t[1]=(n>>16)&0xFF; t[2]=(n>>8)&0xFF; t[3]=n&0xFF; hbuf_write(&b,(const char*)t,4); break;
            case 'V': t[0]=n&0xFF; t[1]=(n>>8)&0xFF; t[2]=(n>>16)&0xFF; t[3]=(n>>24)&0xFF; hbuf_write(&b,(const char*)t,4); break;
            default: break;
            }
        }
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_unpack(hval fmtv, hval datav) {
    hstr *f = hp_std_as_str(fmtv), *d = hp_std_as_str(datav);
    harr *out = hp_arr_new();
    size_t pos = 0;
    int idx = 1;
    char ch = f->len ? f->data[0] : 0;
    const char *name = (f->len > 1 && !isdigit((unsigned char)f->data[1])) ? f->data + 1 : NULL;
    char kbuf[64];
    if (name) snprintf(kbuf, sizeof kbuf, "%s", name);
    else snprintf(kbuf, sizeof kbuf, "%d", idx);
    if (ch == 'H') {
        hp_arr_set(out, hp_of_str(hp_str_cstr(kbuf)), hp_of_str(hp_bytes_to_hex((const unsigned char *)d->data, d->len)));
    } else if (ch == 'C' && pos < d->len) {
        hp_arr_set(out, hp_of_str(hp_str_cstr(kbuf)), hp_of_int((unsigned char)d->data[pos]));
    } else if (ch == 'n' && pos + 2 <= d->len) {
        uint16_t v = (uint16_t)(((unsigned char)d->data[pos] << 8) | (unsigned char)d->data[pos+1]);
        hp_arr_set(out, hp_of_str(hp_str_cstr(kbuf)), hp_of_int(v));
    } else if (ch == 'v' && pos + 2 <= d->len) {
        uint16_t v = (uint16_t)((unsigned char)d->data[pos] | ((unsigned char)d->data[pos+1] << 8));
        hp_arr_set(out, hp_of_str(hp_str_cstr(kbuf)), hp_of_int(v));
    } else if (ch == 'N' && pos + 4 <= d->len) {
        uint32_t v = ((uint32_t)(unsigned char)d->data[pos]<<24)|((uint32_t)(unsigned char)d->data[pos+1]<<16)|((uint32_t)(unsigned char)d->data[pos+2]<<8)|(unsigned char)d->data[pos+3];
        hp_arr_set(out, hp_of_str(hp_str_cstr(kbuf)), hp_of_int(v));
    } else if (ch == 'V' && pos + 4 <= d->len) {
        uint32_t v = (uint32_t)(unsigned char)d->data[pos]|((uint32_t)(unsigned char)d->data[pos+1]<<8)|((uint32_t)(unsigned char)d->data[pos+2]<<16)|((uint32_t)(unsigned char)d->data[pos+3]<<24);
        hp_arr_set(out, hp_of_str(hp_str_cstr(kbuf)), hp_of_int(v));
    }
    return hp_of_arr(out);
}

/* =====================================================================
 * 8. standard: Filesystem, Directory, CSV & INI
 * ===================================================================== */
#if !defined(_WIN32)
#define HP_MAX_DIRS 64
static DIR *g_dirs[HP_MAX_DIRS];
hval hpbi_opendir(hval pv) {
    DIR *d = opendir(hp_std_as_str(pv)->data);
    if (!d) RETB(false);
    for (int i = 1; i < HP_MAX_DIRS; i++) {
        if (!g_dirs[i]) { g_dirs[i] = d; RETI(i); }
    }
    closedir(d); RETB(false);
}
hval hpbi_readdir(hval hv) {
    int64_t i = hp_val_to_int(hv);
    if (i <= 0 || i >= HP_MAX_DIRS || !g_dirs[i]) RETB(false);
    struct dirent *e = readdir(g_dirs[i]);
    if (!e) RETB(false);
    RETS(hp_str_cstr(e->d_name));
}
hval hpbi_rewinddir(hval hv) {
    int64_t i = hp_val_to_int(hv);
    if (i > 0 && i < HP_MAX_DIRS && g_dirs[i]) rewinddir(g_dirs[i]);
    return hp_null;
}
hval hpbi_closedir(hval hv) {
    int64_t i = hp_val_to_int(hv);
    if (i > 0 && i < HP_MAX_DIRS && g_dirs[i]) { closedir(g_dirs[i]); g_dirs[i] = NULL; }
    return hp_null;
}
hval hpbi_chdir(hval pv) { RETB(chdir(hp_std_as_str(pv)->data) == 0); }
hval hpbi_fnmatch(hval pat, hval str, hval flags) {
    RETB(fnmatch(hp_std_as_str(pat)->data, hp_std_as_str(str)->data, (int)hp_val_to_int(flags)) == 0);
}
#else
hval hpbi_opendir(hval pv) { (void)pv; RETB(false); }
hval hpbi_readdir(hval hv) { (void)hv; RETB(false); }
hval hpbi_rewinddir(hval hv) { (void)hv; return hp_null; }
hval hpbi_closedir(hval hv) { (void)hv; return hp_null; }
hval hpbi_chdir(hval pv) { RETB(_chdir(hp_std_as_str(pv)->data) == 0); }
hval hpbi_fnmatch(hval pat, hval str, hval flags) { (void)pat; (void)str; (void)flags; RETB(false); }
#endif

hval hpbi_readfile(hval pv) {
    FILE *f = fopen(hp_std_as_str(pv)->data, "rb");
    if (!f) RETB(false);
    char tmp[4096]; size_t nr; int64_t total = 0;
    while ((nr = fread(tmp, 1, sizeof tmp, f)) > 0) { hp_stdout_write(tmp, nr); total += (int64_t)nr; }
    fclose(f);
    RETI(total);
}

hval hpbi_rewind(hval fh) {
    int idx = 0; FILE *f = hp_file_lookup(fh, &idx);
    if (!f) RETB(false);
    hp_file_reset_rbuf(idx);
    rewind(f);
    RETB(true);
}

hval hpbi_fseek(hval fh, hval offv, hval whencev) {
    int idx = 0; FILE *f = hp_file_lookup(fh, &idx);
    if (!f) RETI(-1);
    hp_file_reset_rbuf(idx);
    int w = whencev.tag == HV_NULL ? SEEK_SET : (int)hp_val_to_int(whencev);
    RETI(fseek(f, (long)hp_val_to_int(offv), w) == 0 ? 0 : -1);
}

hval hpbi_ftell(hval fh) {
    int idx = 0; FILE *f = hp_file_lookup(fh, &idx);
    if (!f) RETB(false);
    long pos = ftell(f);
    if (pos < 0) RETB(false);
    RETI((int64_t)pos - (int64_t)(g_fbuf[idx].end - g_fbuf[idx].pos));
}

hval hpbi_fflush(hval fh) {
    FILE *f = hp_file_lookup(fh, NULL);
    if (!f) RETB(false);
    RETB(fflush(f) == 0);
}

hval hpbi_fputs(hval fh, hval data) { return hpbi_fwrite(fh, data); }

hval hpbi_fpassthru(hval fh) {
    int idx = 0; FILE *f = hp_file_lookup(fh, &idx);
    if (!f) RETB(false);
    char tmp[4096]; size_t nr; int64_t total = 0;
    while ((nr = fread(tmp, 1, sizeof tmp, f)) > 0) { hp_stdout_write(tmp, nr); total += (int64_t)nr; }
    RETI(total);
}

hval hpbi_tmpfile(void) {
    FILE *f = tmpfile();
    if (!f) RETB(false);
    int idx = hp_file_register(f);
    if (idx < 0) { fclose(f); RETB(false); }
    RETI(idx);
}

hval hpbi_ftruncate(hval fh, hval szv) {
#if !defined(_WIN32)
    int idx = 0; FILE *f = hp_file_lookup(fh, &idx);
    if (!f) RETB(false);
    fflush(f);
    hp_file_reset_rbuf(idx);
    RETB(ftruncate(fileno(f), (off_t)hp_val_to_int(szv)) == 0);
#else
    (void)fh; (void)szv; RETB(false);
#endif
}

hval hpbi_flock(hval fh, hval opv) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(fh, NULL);
    if (!f) RETB(false);
    int op = (int)hp_val_to_int(opv);
    int fop = (op & 1) ? LOCK_SH : (op & 2) ? LOCK_EX : LOCK_UN;
    if (op & 4) fop |= LOCK_NB;
    RETB(flock(fileno(f), fop) == 0);
#else
    (void)fh; (void)opv; RETB(false);
#endif
}

static hval hp_stat_to_arr(const struct stat *st) {
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("size")), hp_of_int((int64_t)st->st_size));
    hp_arr_set(a, hp_of_str(hp_str_lit("mode")), hp_of_int((int64_t)st->st_mode));
    hp_arr_set(a, hp_of_str(hp_str_lit("ino")), hp_of_int((int64_t)st->st_ino));
    hp_arr_set(a, hp_of_str(hp_str_lit("nlink")), hp_of_int((int64_t)st->st_nlink));
    hp_arr_set(a, hp_of_str(hp_str_lit("uid")), hp_of_int((int64_t)st->st_uid));
    hp_arr_set(a, hp_of_str(hp_str_lit("gid")), hp_of_int((int64_t)st->st_gid));
    hp_arr_set(a, hp_of_str(hp_str_lit("atime")), hp_of_int((int64_t)st->st_atime));
    hp_arr_set(a, hp_of_str(hp_str_lit("mtime")), hp_of_int((int64_t)st->st_mtime));
    hp_arr_set(a, hp_of_str(hp_str_lit("ctime")), hp_of_int((int64_t)st->st_ctime));
    return hp_of_arr(a);
}

hval hpbi_stat(hval pv) {
    struct stat st;
    if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false);
    return hp_stat_to_arr(&st);
}
hval hpbi_lstat(hval pv) {
#if !defined(_WIN32)
    struct stat st;
    if (lstat(hp_std_as_str(pv)->data, &st) != 0) RETB(false);
    return hp_stat_to_arr(&st);
#else
    return hpbi_stat(pv);
#endif
}
hval hpbi_fstat(hval fh) {
    FILE *f = hp_file_lookup(fh, NULL);
    if (!f) RETB(false);
    struct stat st;
    if (fstat(fileno(f), &st) != 0) RETB(false);
    return hp_stat_to_arr(&st);
}
hval hpbi_fileatime(hval pv) { struct stat st; if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false); RETI((int64_t)st.st_atime); }
hval hpbi_filectime(hval pv) { struct stat st; if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false); RETI((int64_t)st.st_ctime); }
hval hpbi_filegroup(hval pv) { struct stat st; if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false); RETI((int64_t)st.st_gid); }
hval hpbi_fileinode(hval pv) { struct stat st; if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false); RETI((int64_t)st.st_ino); }
hval hpbi_fileowner(hval pv) { struct stat st; if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false); RETI((int64_t)st.st_uid); }
hval hpbi_fileperms(hval pv) { struct stat st; if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false); RETI((int64_t)st.st_mode); }
hval hpbi_filetype(hval pv) {
    struct stat st;
    if (stat(hp_std_as_str(pv)->data, &st) != 0) RETB(false);
    if (S_ISREG(st.st_mode)) RETS(hp_str_lit("file"));
    if (S_ISDIR(st.st_mode)) RETS(hp_str_lit("dir"));
#if !defined(_WIN32)
    if (S_ISLNK(st.st_mode)) RETS(hp_str_lit("link"));
    if (S_ISFIFO(st.st_mode)) RETS(hp_str_lit("fifo"));
#endif
    RETS(hp_str_lit("unknown"));
}
hval hpbi_is_writeable(hval pv)  { return hpbi_is_writable(pv); }
hval hpbi_is_executable(hval pv) {
#if !defined(_WIN32)
    RETB(access(hp_std_as_str(pv)->data, X_OK) == 0);
#else
    (void)pv; RETB(false);
#endif
}
hval hpbi_is_link(hval pv) {
#if !defined(_WIN32)
    struct stat st;
    RETB(lstat(hp_std_as_str(pv)->data, &st) == 0 && S_ISLNK(st.st_mode));
#else
    (void)pv; RETB(false);
#endif
}
hval hpbi_chmod(hval pv, hval mv) { RETB(chmod(hp_std_as_str(pv)->data, (unsigned)hp_val_to_int(mv)) == 0); }
hval hpbi_clearstatcache(void) { return hp_null; }
hval hpbi_disk_total_space(hval pv) {
#if !defined(_WIN32)
    struct statvfs v;
    if (statvfs(hp_std_as_str(pv)->data, &v) != 0) RETB(false);
    RETF((double)v.f_blocks * (double)v.f_frsize);
#else
    (void)pv; RETB(false);
#endif
}
hval hpbi_disk_free_space(hval pv) {
#if !defined(_WIN32)
    struct statvfs v;
    if (statvfs(hp_std_as_str(pv)->data, &v) != 0) RETB(false);
    RETF((double)v.f_bavail * (double)v.f_frsize);
#else
    (void)pv; RETB(false);
#endif
}
hval hpbi_diskfreespace(hval pv) { return hpbi_disk_free_space(pv); }
hval hpbi_readlink(hval pv) {
#if !defined(_WIN32)
    char buf[1024];
    ssize_t n = readlink(hp_std_as_str(pv)->data, buf, sizeof buf - 1);
    if (n < 0) RETB(false);
    buf[n] = 0; RETS(hp_str_new(buf, (size_t)n));
#else
    (void)pv; RETB(false);
#endif
}
hval hpbi_symlink(hval t, hval l) {
#if !defined(_WIN32)
    RETB(symlink(hp_std_as_str(t)->data, hp_std_as_str(l)->data) == 0);
#else
    (void)t; (void)l; RETB(false);
#endif
}
hval hpbi_link(hval t, hval l) {
#if !defined(_WIN32)
    RETB(link(hp_std_as_str(t)->data, hp_std_as_str(l)->data) == 0);
#else
    (void)t; (void)l; RETB(false);
#endif
}
hval hpbi_umask(hval mv) {
#if !defined(_WIN32)
    if (mv.tag == HV_NULL) { mode_t m = umask(0); umask(m); RETI((int64_t)m); }
    RETI((int64_t)umask((mode_t)hp_val_to_int(mv)));
#else
    (void)mv; RETI(0);
#endif
}
hval hpbi_gethostname(void) {
    char buf[256] = "";
    if (gethostname(buf, sizeof buf - 1) != 0) RETB(false);
    RETS(hp_str_cstr(buf));
}
hval hpbi_getmypid(void) {
#if !defined(_WIN32)
    RETI((int64_t)getpid());
#else
    RETI((int64_t)GetCurrentProcessId());
#endif
}
hval hpbi_getmyuid(void) {
#if !defined(_WIN32)
    RETI((int64_t)getuid());
#else
    RETI(0);
#endif
}
hval hpbi_getmygid(void) {
#if !defined(_WIN32)
    RETI((int64_t)getgid());
#else
    RETI(0);
#endif
}

hval hpbi_fputcsv(hval fh, hval arrv, hval sepv, hval encv) {
    FILE *f = hp_file_lookup(fh, NULL);
    if (!f || arrv.tag != HV_ARR) RETB(false);
    char sep = (sepv.tag == HV_STR && sepv.u.s->len) ? sepv.u.s->data[0] : ',';
    char enc = (encv.tag == HV_STR && encv.u.s->len) ? encv.u.s->data[0] : '"';
    Buf b; buf_init(&b);
    for (size_t i = 0; i < arrv.u.a->len; i++) {
        if (i > 0) buf_putc(&b, sep);
        hstr *s = hp_val_to_str(arrv.u.a->vals[i]);
        bool need_q = (memchr(s->data, sep, s->len) || memchr(s->data, enc, s->len) || memchr(s->data, '\n', s->len) || memchr(s->data, ' ', s->len));
        if (need_q) buf_putc(&b, enc);
        for (size_t k = 0; k < s->len; k++) {
            if (s->data[k] == enc) buf_putc(&b, enc);
            buf_putc(&b, s->data[k]);
        }
        if (need_q) buf_putc(&b, enc);
    }
    buf_putc(&b, '\n');
    size_t w = fwrite(b.data, 1, b.len, f);
    buf_free(&b);
    RETI((int64_t)w);
}

hval hpbi_fgetcsv(hval fh, hval lenv, hval sepv, hval encv) {
    (void)lenv;
    int idx = 0; FILE *f = hp_file_lookup(fh, &idx);
    if (!f) RETB(false);
    char line[4096];
    if (!fgets(line, sizeof line, f)) RETB(false);
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
    hval sep = sepv.tag == HV_STR ? sepv : hp_of_str(hp_str_lit(","));
    hval enc = encv.tag == HV_STR ? encv : hp_of_str(hp_str_lit("\""));
    return hpbi_str_getcsv(hp_of_str(hp_str_new(line, n)), sep, enc, hp_of_str(hp_str_lit("\\")));
}

hval hpbi_parse_ini_string(hval sv, hval secv) {
    hstr *s = hp_std_as_str(sv);
    bool with_sec = hp_val_to_bool(secv);
    harr *root = hp_arr_new();
    harr *cur = root;
    const char *p = s->data, *end = s->data + s->len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t ll = nl ? (size_t)(nl - p) : (size_t)(end - p);
        while (ll > 0 && (p[ll - 1] == '\r' || isspace((unsigned char)p[ll - 1]))) ll--;
        size_t off = 0;
        while (off < ll && isspace((unsigned char)p[off])) off++;
        if (off < ll && p[off] != ';' && p[off] != '#') {
            if (p[off] == '[' && p[ll - 1] == ']') {
                if (with_sec) {
                    char sname[128];
                    size_t sl = ll - off - 2;
                    if (sl >= sizeof sname) sl = sizeof sname - 1;
                    memcpy(sname, p + off + 1, sl); sname[sl] = 0;
                    cur = hp_arr_new();
                    hp_arr_set(root, hp_of_str(hp_str_cstr(sname)), hp_of_arr(cur));
                }
            } else {
                const char *eq = memchr(p + off, '=', ll - off);
                if (eq) {
                    size_t kl = (size_t)(eq - (p + off));
                    while (kl > 0 && isspace((unsigned char)p[off + kl - 1])) kl--;
                    char kbuf[128];
                    if (kl >= sizeof kbuf) kl = sizeof kbuf - 1;
                    memcpy(kbuf, p + off, kl); kbuf[kl] = 0;
                    char vbuf[1024];
                    size_t vl = (size_t)((p + ll) - (eq + 1));
                    if (vl >= sizeof vbuf) vl = sizeof vbuf - 1;
                    memcpy(vbuf, eq + 1, vl); vbuf[vl] = 0;
                    char clean[1024];
                    hp_yaml_trim_unquote(vbuf, clean, sizeof clean);
                    hp_arr_set(cur, hp_of_str(hp_str_cstr(kbuf)), hp_of_str(hp_str_cstr(clean)));
                }
            }
        }
        p = nl ? nl + 1 : end;
    }
    return hp_of_arr(root);
}

hval hpbi_parse_ini_file(hval pv, hval secv) {
    FILE *f = fopen(hp_std_as_str(pv)->data, "rb");
    if (!f) RETB(false);
    Buf b; buf_init(&b);
    char tmp[4096]; size_t nr;
    while ((nr = fread(tmp, 1, sizeof tmp, f)) > 0) hbuf_write(&b, tmp, nr);
    fclose(f);
    hval r = hpbi_parse_ini_string(hp_of_str(hp_str_take_buf(&b)), secv);
    return r;
}

/* =====================================================================
 * 9. mbstring (30 UTF-8 functions)
 * ===================================================================== */
static size_t hp_utf8_char_len(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

static uint32_t hp_utf8_decode_at(const char *s, size_t n, size_t *pos) {
    unsigned char c = (unsigned char)s[*pos];
    if (c < 0x80) { (*pos)++; return c; }
    if ((c & 0xE0) == 0xC0 && *pos + 1 < n) {
        uint32_t cp = ((uint32_t)(c & 0x1F) << 6) | ((unsigned char)s[*pos + 1] & 0x3F);
        *pos += 2; return cp;
    }
    if ((c & 0xF0) == 0xE0 && *pos + 2 < n) {
        uint32_t cp = ((uint32_t)(c & 0x0F) << 12) | (((unsigned char)s[*pos + 1] & 0x3F) << 6) | ((unsigned char)s[*pos + 2] & 0x3F);
        *pos += 3; return cp;
    }
    if ((c & 0xF8) == 0xF0 && *pos + 3 < n) {
        uint32_t cp = ((uint32_t)(c & 0x07) << 18) | (((unsigned char)s[*pos + 1] & 0x3F) << 12) | (((unsigned char)s[*pos + 2] & 0x3F) << 6) | ((unsigned char)s[*pos + 3] & 0x3F);
        *pos += 4; return cp;
    }
    (*pos)++; return 0xFFFD;
}

static void hp_utf8_encode_cp(Buf *b, uint32_t cp) {
    if (cp < 0x80) buf_putc(b, (char)cp);
    else if (cp < 0x800) { buf_putc(b, (char)(0xC0 | (cp >> 6))); buf_putc(b, (char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) {
        buf_putc(b, (char)(0xE0 | (cp >> 12)));
        buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        buf_putc(b, (char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        buf_putc(b, (char)(0xF0 | (cp >> 18)));
        buf_putc(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
        buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        buf_putc(b, (char)(0x80 | (cp & 0x3F)));
    }
}

static size_t hp_utf8_count(const char *s, size_t n) {
    size_t i = 0, c = 0;
    while (i < n) { i += hp_utf8_char_len((unsigned char)s[i]); if (i > n) i = n; c++; }
    return c;
}

static size_t hp_utf8_byte_offset(const char *s, size_t n, size_t char_idx) {
    size_t i = 0, c = 0;
    while (i < n && c < char_idx) { i += hp_utf8_char_len((unsigned char)s[i]); if (i > n) i = n; c++; }
    return i;
}

static uint32_t hp_cp_lower(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    if (cp >= 0xC0 && cp <= 0xD6) return cp + 32;
    if (cp >= 0xD8 && cp <= 0xDE) return cp + 32;
    return cp;
}
static uint32_t hp_cp_upper(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') return cp - 32;
    if (cp >= 0xE0 && cp <= 0xF6) return cp - 32;
    if (cp >= 0xF8 && cp <= 0xFE) return cp - 32;
    return cp;
}

hval hpbi_mb_strlen(hval sv) { hstr *s = hp_std_as_str(sv); RETI((int64_t)hp_utf8_count(s->data, s->len)); }

hval hpbi_mb_substr(hval sv, hval startv, hval lenv) {
    hstr *s = hp_std_as_str(sv);
    int64_t total = (int64_t)hp_utf8_count(s->data, s->len);
    int64_t st = hp_val_to_int(startv);
    if (st < 0) st = total + st;
    if (st < 0) st = 0;
    if (st >= total) RETS(hp_str_lit(""));
    int64_t ln = lenv.tag == HV_NULL ? (total - st) : hp_val_to_int(lenv);
    if (ln < 0) ln = (total - st) + ln;
    if (ln <= 0) RETS(hp_str_lit(""));
    size_t b0 = hp_utf8_byte_offset(s->data, s->len, (size_t)st);
    size_t b1 = hp_utf8_byte_offset(s->data, s->len, (size_t)(st + ln));
    RETS(hp_str_new(s->data + b0, b1 - b0));
}

hval hpbi_mb_strcut(hval sv, hval startv, hval lenv) {
    hstr *s = hp_std_as_str(sv);
    int64_t st = hp_val_to_int(startv);
    if (st < 0) st = (int64_t)s->len + st;
    if (st < 0) st = 0;
    if ((size_t)st >= s->len) RETS(hp_str_lit(""));
    while (st > 0 && (((unsigned char)s->data[st]) & 0xC0) == 0x80) st--;
    size_t end = lenv.tag == HV_NULL ? s->len : (size_t)(st + hp_val_to_int(lenv));
    if (end > s->len) end = s->len;
    while (end > (size_t)st && end < s->len && (((unsigned char)s->data[end]) & 0xC0) == 0x80) end--;
    RETS(hp_str_new(s->data + st, end - (size_t)st));
}

static int64_t hp_mb_find(hstr *h, hstr *n, int64_t char_off, bool last, bool fold) {
    if (n->len == 0) return char_off < 0 ? 0 : char_off;
    size_t start_b = char_off > 0 ? hp_utf8_byte_offset(h->data, h->len, (size_t)char_off) : 0;
    int64_t found = -1;
    size_t ci = char_off > 0 ? (size_t)char_off : 0;
    for (size_t bi = start_b; bi + n->len <= h->len; ) {
        bool match = true;
        if (!fold) {
            match = (memcmp(h->data + bi, n->data, n->len) == 0);
        } else {
            size_t pi = bi, qi = 0;
            while (qi < n->len && pi < h->len) {
                if (hp_cp_lower(hp_utf8_decode_at(h->data, h->len, &pi)) != hp_cp_lower(hp_utf8_decode_at(n->data, n->len, &qi))) { match = false; break; }
            }
            if (qi != n->len) match = false;
        }
        if (match) {
            found = (int64_t)ci;
            if (!last) return found;
        }
        bi += hp_utf8_char_len((unsigned char)h->data[bi]);
        ci++;
    }
    return found;
}

hval hpbi_mb_strpos(hval h, hval n, hval off)  { int64_t p = hp_mb_find(hp_std_as_str(h), hp_std_as_str(n), hp_val_to_int(off), false, false); if (p < 0) RETB(false); RETI(p); }
hval hpbi_mb_strrpos(hval h, hval n, hval off) { int64_t p = hp_mb_find(hp_std_as_str(h), hp_std_as_str(n), hp_val_to_int(off), true, false);  if (p < 0) RETB(false); RETI(p); }
hval hpbi_mb_stripos(hval h, hval n, hval off) { int64_t p = hp_mb_find(hp_std_as_str(h), hp_std_as_str(n), hp_val_to_int(off), false, true);  if (p < 0) RETB(false); RETI(p); }
hval hpbi_mb_strripos(hval h, hval n, hval off){ int64_t p = hp_mb_find(hp_std_as_str(h), hp_std_as_str(n), hp_val_to_int(off), true, true);   if (p < 0) RETB(false); RETI(p); }

hval hpbi_mb_strstr(hval hv, hval nv, hval before) {
    hstr *h = hp_std_as_str(hv), *n = hp_std_as_str(nv);
    int64_t p = hp_mb_find(h, n, 0, false, false);
    if (p < 0) RETB(false);
    size_t bo = hp_utf8_byte_offset(h->data, h->len, (size_t)p);
    RETS(hp_val_to_bool(before) ? hp_str_new(h->data, bo) : hp_str_new(h->data + bo, h->len - bo));
}
hval hpbi_mb_strrchr(hval hv, hval nv, hval before) {
    hstr *h = hp_std_as_str(hv), *n = hp_std_as_str(nv);
    int64_t p = hp_mb_find(h, n, 0, true, false);
    if (p < 0) RETB(false);
    size_t bo = hp_utf8_byte_offset(h->data, h->len, (size_t)p);
    RETS(hp_val_to_bool(before) ? hp_str_new(h->data, bo) : hp_str_new(h->data + bo, h->len - bo));
}
hval hpbi_mb_stristr(hval hv, hval nv, hval before) {
    hstr *h = hp_std_as_str(hv), *n = hp_std_as_str(nv);
    int64_t p = hp_mb_find(h, n, 0, false, true);
    if (p < 0) RETB(false);
    size_t bo = hp_utf8_byte_offset(h->data, h->len, (size_t)p);
    RETS(hp_val_to_bool(before) ? hp_str_new(h->data, bo) : hp_str_new(h->data + bo, h->len - bo));
}

hval hpbi_mb_substr_count(hval hv, hval nv) {
    hstr *h = hp_std_as_str(hv), *n = hp_std_as_str(nv);
    if (!n->len) RETI(0);
    int64_t cnt = 0; size_t pos = 0;
    while (pos + n->len <= h->len) {
        const char *hit = NULL;
        for (size_t i = pos; i + n->len <= h->len; i++) {
            if (memcmp(h->data + i, n->data, n->len) == 0) { hit = h->data + i; break; }
        }
        if (!hit) break;
        cnt++; pos = (size_t)(hit - h->data) + n->len;
    }
    RETI(cnt);
}

hval hpbi_mb_str_split(hval sv, hval lenv) {
    hstr *s = hp_std_as_str(sv);
    size_t chunk = lenv.tag == HV_NULL ? 1 : (size_t)hp_val_to_int(lenv);
    if (chunk < 1) chunk = 1;
    harr *a = hp_arr_new();
    size_t pos = 0;
    while (pos < s->len) {
        size_t st = pos, got = 0;
        while (pos < s->len && got < chunk) { pos += hp_utf8_char_len((unsigned char)s->data[pos]); if (pos > s->len) pos = s->len; got++; }
        hp_arr_push_take(a, hp_of_str(hp_str_new(s->data + st, pos - st)));
    }
    return hp_of_arr(a);
}

hval hpbi_mb_strtoupper(hval sv) {
    hstr *s = hp_std_as_str(sv); Buf b; buf_init(&b);
    size_t i = 0; while (i < s->len) hp_utf8_encode_cp(&b, hp_cp_upper(hp_utf8_decode_at(s->data, s->len, &i)));
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_strtolower(hval sv) {
    hstr *s = hp_std_as_str(sv); Buf b; buf_init(&b);
    size_t i = 0; while (i < s->len) hp_utf8_encode_cp(&b, hp_cp_lower(hp_utf8_decode_at(s->data, s->len, &i)));
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_ucfirst(hval sv) {
    hstr *s = hp_std_as_str(sv); if (!s->len) RETS(hp_str_lit(""));
    Buf b; buf_init(&b); size_t i = 0;
    hp_utf8_encode_cp(&b, hp_cp_upper(hp_utf8_decode_at(s->data, s->len, &i)));
    if (i < s->len) hbuf_write(&b, s->data + i, s->len - i);
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_lcfirst(hval sv) {
    hstr *s = hp_std_as_str(sv); if (!s->len) RETS(hp_str_lit(""));
    Buf b; buf_init(&b); size_t i = 0;
    hp_utf8_encode_cp(&b, hp_cp_lower(hp_utf8_decode_at(s->data, s->len, &i)));
    if (i < s->len) hbuf_write(&b, s->data + i, s->len - i);
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_convert_case(hval sv, hval modev) {
    int m = (int)hp_val_to_int(modev);
    if (m == 0) return hpbi_mb_strtoupper(sv);
    if (m == 1) return hpbi_mb_strtolower(sv);
    hstr *s = hp_std_as_str(sv); Buf b; buf_init(&b);
    size_t i = 0; bool new_word = true;
    while (i < s->len) {
        uint32_t cp = hp_utf8_decode_at(s->data, s->len, &i);
        bool is_sep = (cp <= ' ' || cp == '-' || cp == '_' || cp == '.');
        hp_utf8_encode_cp(&b, new_word ? hp_cp_upper(cp) : hp_cp_lower(cp));
        new_word = is_sep;
    }
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_trim(hval sv)  { return hpbi_trim(sv); }
hval hpbi_mb_ltrim(hval sv) { return hpbi_ltrim(sv, hp_null); }
hval hpbi_mb_rtrim(hval sv) { return hpbi_rtrim(sv, hp_null); }
hval hpbi_mb_str_pad(hval sv, hval lenv, hval padv) {
    hstr *s = hp_std_as_str(sv);
    int64_t target = hp_val_to_int(lenv);
    int64_t cur = (int64_t)hp_utf8_count(s->data, s->len);
    if (cur >= target) RETS(hp_str_copy(s));
    hstr *pad = padv.tag == HV_STR && padv.u.s->len ? padv.u.s : hp_str_lit(" ");
    Buf b; buf_init(&b);
    hbuf_write(&b, s->data, s->len);
    while (cur < target) {
        size_t pi = 0;
        while (pi < pad->len && cur < target) {
            size_t cl = hp_utf8_char_len((unsigned char)pad->data[pi]);
            if (pi + cl > pad->len) cl = pad->len - pi;
            hbuf_write(&b, pad->data + pi, cl);
            pi += cl; cur++;
        }
    }
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_strwidth(hval sv) { return hpbi_mb_strlen(sv); }
hval hpbi_mb_strimwidth(hval sv, hval startv, hval widthv, hval markv) {
    hstr *sub = hp_std_as_str(hpbi_mb_substr(sv, startv, widthv));
    if (markv.tag == HV_STR && markv.u.s->len && (int64_t)hp_utf8_count(hp_std_as_str(sv)->data, hp_std_as_str(sv)->len) > hp_val_to_int(startv) + hp_val_to_int(widthv)) {
        RETS(hp_str_concat2(sub, markv.u.s));
    }
    RETS(sub);
}
hval hpbi_mb_ord(hval sv) {
    hstr *s = hp_std_as_str(sv);
    if (!s->len) RETB(false);
    size_t i = 0;
    RETI((int64_t)hp_utf8_decode_at(s->data, s->len, &i));
}
hval hpbi_mb_chr(hval cpv) {
    int64_t cp = hp_val_to_int(cpv);
    if (cp < 0 || cp > 0x10FFFF) RETB(false);
    Buf b; buf_init(&b);
    hp_utf8_encode_cp(&b, (uint32_t)cp);
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_check_encoding(hval sv) {
    hstr *s = hp_std_as_str(sv);
    size_t i = 0;
    while (i < s->len) {
        unsigned char c = (unsigned char)s->data[i];
        if (c < 0x80) { i++; continue; }
        size_t need = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        if (!need || i + need > s->len) RETB(false);
        for (size_t k = 1; k < need; k++) if ((((unsigned char)s->data[i + k]) & 0xC0) != 0x80) RETB(false);
        i += need;
    }
    RETB(true);
}
hval hpbi_mb_scrub(hval sv) {
    hstr *s = hp_std_as_str(sv); Buf b; buf_init(&b);
    size_t i = 0;
    while (i < s->len) {
        uint32_t cp = hp_utf8_decode_at(s->data, s->len, &i);
        hp_utf8_encode_cp(&b, cp == 0xFFFD ? '?' : cp);
    }
    RETS(hp_str_take_buf(&b));
}
hval hpbi_mb_internal_encoding(hval encv) {
    if (encv.tag == HV_STR && encv.u.s->len) {
        snprintf(hp_mb_encoding, sizeof hp_mb_encoding, "%s", encv.u.s->data);
        RETB(true);
    }
    RETS(hp_str_cstr(hp_mb_encoding));
}
hval hpbi_mb_detect_encoding(hval sv) {
    RETS(hp_val_to_bool(hpbi_mb_check_encoding(sv)) ? hp_str_lit("UTF-8") : hp_str_lit("ISO-8859-1"));
}
hval hpbi_mb_list_encodings(void) {
    harr *a = hp_arr_new();
    hp_arr_push_take(a, hp_of_str(hp_str_lit("UTF-8")));
    hp_arr_push_take(a, hp_of_str(hp_str_lit("ASCII")));
    hp_arr_push_take(a, hp_of_str(hp_str_lit("ISO-8859-1")));
    return hp_of_arr(a);
}

/* =====================================================================
 * 10. date core (12)
 * ===================================================================== */
static void hp_get_tm(hval tsv, bool utc, struct tm *out, time_t *ts_out) {
    time_t t = tsv.tag == HV_NULL ? time(NULL) : (time_t)hp_val_to_int(tsv);
    if (ts_out) *ts_out = t;
#if defined(_WIN32)
    if (utc) gmtime_s(out, &t); else localtime_s(out, &t);
#else
    if (utc) gmtime_r(&t, out); else localtime_r(&t, out);
#endif
}

hval hpbi_gmdate(hval fmtv, hval tsv) {
    hstr *fmt = hp_std_as_str(fmtv);
    struct tm tm; hp_get_tm(tsv, true, &tm, NULL);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < fmt->len; i++) {
        char c = fmt->data[i];
        char tmp[32];
        switch (c) {
        case 'Y': snprintf(tmp, sizeof tmp, "%04d", tm.tm_year + 1900); buf_puts(&b, tmp); break;
        case 'y': snprintf(tmp, sizeof tmp, "%02d", (tm.tm_year + 1900) % 100); buf_puts(&b, tmp); break;
        case 'm': snprintf(tmp, sizeof tmp, "%02d", tm.tm_mon + 1); buf_puts(&b, tmp); break;
        case 'n': snprintf(tmp, sizeof tmp, "%d", tm.tm_mon + 1); buf_puts(&b, tmp); break;
        case 'd': snprintf(tmp, sizeof tmp, "%02d", tm.tm_mday); buf_puts(&b, tmp); break;
        case 'j': snprintf(tmp, sizeof tmp, "%d", tm.tm_mday); buf_puts(&b, tmp); break;
        case 'H': snprintf(tmp, sizeof tmp, "%02d", tm.tm_hour); buf_puts(&b, tmp); break;
        case 'i': snprintf(tmp, sizeof tmp, "%02d", tm.tm_min); buf_puts(&b, tmp); break;
        case 's': snprintf(tmp, sizeof tmp, "%02d", tm.tm_sec); buf_puts(&b, tmp); break;
        case 'w': snprintf(tmp, sizeof tmp, "%d", tm.tm_wday); buf_puts(&b, tmp); break;
        case 'z': snprintf(tmp, sizeof tmp, "%d", tm.tm_yday); buf_puts(&b, tmp); break;
        case 'U': snprintf(tmp, sizeof tmp, "%lld", (long long)(tsv.tag == HV_NULL ? time(NULL) : hp_val_to_int(tsv))); buf_puts(&b, tmp); break;
        case '\\': if (i + 1 < fmt->len) buf_putc(&b, fmt->data[++i]); break;
        default: buf_putc(&b, c); break;
        }
    }
    RETS(hp_str_take_buf(&b));
}

hval hpbi_gmmktime(hval h, hval m, hval s, hval mo, hval d, hval y) {
    struct tm tm; memset(&tm, 0, sizeof tm);
    tm.tm_hour = (int)hp_val_to_int(h);
    tm.tm_min  = (int)hp_val_to_int(m);
    tm.tm_sec  = (int)hp_val_to_int(s);
    tm.tm_mon  = (int)hp_val_to_int(mo) - 1;
    tm.tm_mday = (int)hp_val_to_int(d);
    tm.tm_year = (int)hp_val_to_int(y) - 1900;
#if !defined(_WIN32)
    RETI((int64_t)timegm(&tm));
#else
    RETI((int64_t)_mkgmtime(&tm));
#endif
}

hval hpbi_idate(hval fmtv, hval tsv) {
    hstr *f = hp_std_as_str(fmtv);
    if (!f->len) RETB(false);
    struct tm tm; time_t t; hp_get_tm(tsv, false, &tm, &t);
    switch (f->data[0]) {
    case 'Y': RETI(tm.tm_year + 1900);
    case 'y': RETI((tm.tm_year + 1900) % 100);
    case 'm': RETI(tm.tm_mon + 1);
    case 'd': RETI(tm.tm_mday);
    case 'H': RETI(tm.tm_hour);
    case 'i': RETI(tm.tm_min);
    case 's': RETI(tm.tm_sec);
    case 'w': RETI(tm.tm_wday);
    case 'z': RETI(tm.tm_yday);
    case 'U': RETI((int64_t)t);
    default: RETB(false);
    }
}

hval hpbi_getdate(hval tsv) {
    struct tm tm; time_t t; hp_get_tm(tsv, false, &tm, &t);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("seconds")), hp_of_int(tm.tm_sec));
    hp_arr_set(a, hp_of_str(hp_str_lit("minutes")), hp_of_int(tm.tm_min));
    hp_arr_set(a, hp_of_str(hp_str_lit("hours")), hp_of_int(tm.tm_hour));
    hp_arr_set(a, hp_of_str(hp_str_lit("mday")), hp_of_int(tm.tm_mday));
    hp_arr_set(a, hp_of_str(hp_str_lit("wday")), hp_of_int(tm.tm_wday));
    hp_arr_set(a, hp_of_str(hp_str_lit("mon")), hp_of_int(tm.tm_mon + 1));
    hp_arr_set(a, hp_of_str(hp_str_lit("year")), hp_of_int(tm.tm_year + 1900));
    hp_arr_set(a, hp_of_str(hp_str_lit("yday")), hp_of_int(tm.tm_yday));
    hp_arr_set(a, hp_of_int(0), hp_of_int((int64_t)t));
    return hp_of_arr(a);
}

hval hpbi_localtime(hval tsv, hval assocv) {
    struct tm tm; hp_get_tm(tsv, false, &tm, NULL);
    harr *a = hp_arr_new();
    if (hp_val_to_bool(assocv)) {
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_sec")), hp_of_int(tm.tm_sec));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_min")), hp_of_int(tm.tm_min));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_hour")), hp_of_int(tm.tm_hour));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_mday")), hp_of_int(tm.tm_mday));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_mon")), hp_of_int(tm.tm_mon));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_year")), hp_of_int(tm.tm_year));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_wday")), hp_of_int(tm.tm_wday));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_yday")), hp_of_int(tm.tm_yday));
        hp_arr_set(a, hp_of_str(hp_str_lit("tm_isdst")), hp_of_int(tm.tm_isdst));
    } else {
        hp_arr_push(a, hp_of_int(tm.tm_sec)); hp_arr_push(a, hp_of_int(tm.tm_min));
        hp_arr_push(a, hp_of_int(tm.tm_hour)); hp_arr_push(a, hp_of_int(tm.tm_mday));
        hp_arr_push(a, hp_of_int(tm.tm_mon)); hp_arr_push(a, hp_of_int(tm.tm_year));
        hp_arr_push(a, hp_of_int(tm.tm_wday)); hp_arr_push(a, hp_of_int(tm.tm_yday));
        hp_arr_push(a, hp_of_int(tm.tm_isdst));
    }
    return hp_of_arr(a);
}

hval hpbi_strftime(hval fmtv, hval tsv) {
    struct tm tm; hp_get_tm(tsv, false, &tm, NULL);
    char buf[512];
    size_t n = strftime(buf, sizeof buf, hp_std_as_str(fmtv)->data, &tm);
    RETS(hp_str_new(buf, n));
}
hval hpbi_gmstrftime(hval fmtv, hval tsv) {
    struct tm tm; hp_get_tm(tsv, true, &tm, NULL);
    char buf[512];
    size_t n = strftime(buf, sizeof buf, hp_std_as_str(fmtv)->data, &tm);
    RETS(hp_str_new(buf, n));
}
hval hpbi_date_default_timezone_set(hval tzv) {
    hstr *tz = hp_std_as_str(tzv);
    if (!tz->len || tz->len >= sizeof hp_default_tz) RETB(false);
    snprintf(hp_default_tz, sizeof hp_default_tz, "%s", tz->data);
#if !defined(_WIN32)
    setenv("TZ", hp_default_tz, 1); tzset();
#endif
    RETB(true);
}
hval hpbi_date_default_timezone_get(void) { RETS(hp_str_cstr(hp_default_tz)); }
hval hpbi_date_parse(hval sv) {
    hstr *s = hp_std_as_str(sv);
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
    sscanf(s->data, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &se);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("year")), y ? hp_of_int(y) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("month")), mo ? hp_of_int(mo) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("day")), d ? hp_of_int(d) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("hour")), hp_of_int(h));
    hp_arr_set(a, hp_of_str(hp_str_lit("minute")), hp_of_int(mi));
    hp_arr_set(a, hp_of_str(hp_str_lit("second")), hp_of_int(se));
    hp_arr_set(a, hp_of_str(hp_str_lit("error_count")), hp_of_int((y && mo && d) ? 0 : 1));
    return hp_of_arr(a);
}
hval hpbi_timezone_identifiers_list(void) {
    static const char *tzs[] = { "UTC", "Europe/Zurich", "Europe/Berlin", "Europe/London", "America/New_York", "America/Los_Angeles", "Asia/Tokyo" };
    harr *a = hp_arr_new();
    for (size_t i = 0; i < sizeof tzs / sizeof tzs[0]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(tzs[i])));
    return hp_of_arr(a);
}
hval hpbi_timezone_offset_get(void) { RETI(0); }

/* =====================================================================
 * 11. posix (20)
 * ===================================================================== */
#if !defined(_WIN32)
#include <sys/utsname.h>
static _Thread_local int g_posix_errno = 0;
hval hpbi_posix_getpid(void)   { RETI((int64_t)getpid()); }
hval hpbi_posix_getppid(void)  { RETI((int64_t)getppid()); }
hval hpbi_posix_getuid(void)   { RETI((int64_t)getuid()); }
hval hpbi_posix_geteuid(void)  { RETI((int64_t)geteuid()); }
hval hpbi_posix_getgid(void)   { RETI((int64_t)getgid()); }
hval hpbi_posix_getegid(void)  { RETI((int64_t)getegid()); }
hval hpbi_posix_getpgrp(void)  { RETI((int64_t)getpgrp()); }
hval hpbi_posix_getsid(hval p) { RETI((int64_t)getsid((pid_t)hp_val_to_int(p))); }
hval hpbi_posix_getlogin(void) { const char *l = getlogin(); if (!l) RETB(false); RETS(hp_str_cstr(l)); }
hval hpbi_posix_kill(hval p, hval sig) { int r = kill((pid_t)hp_val_to_int(p), (int)hp_val_to_int(sig)); if (r) g_posix_errno = errno; RETB(r == 0); }
hval hpbi_posix_isatty(hval fd) { RETB(isatty((int)hp_val_to_int(fd)) == 1); }
hval hpbi_posix_getcwd(void) { char buf[1024]; if (!getcwd(buf, sizeof buf)) { g_posix_errno = errno; RETB(false); } RETS(hp_str_cstr(buf)); }
hval hpbi_posix_access(hval pv, hval mv) { int r = access(hp_std_as_str(pv)->data, (int)hp_val_to_int(mv)); if (r) g_posix_errno = errno; RETB(r == 0); }
hval hpbi_posix_mkfifo(hval pv, hval mv) { int r = mkfifo(hp_std_as_str(pv)->data, (mode_t)hp_val_to_int(mv)); if (r) g_posix_errno = errno; RETB(r == 0); }
hval hpbi_posix_strerror(hval ev) { RETS(hp_str_cstr(strerror((int)hp_val_to_int(ev)))); }
hval hpbi_posix_errno(void) { RETI(g_posix_errno); }
hval hpbi_posix_get_last_error(void) { RETI(g_posix_errno); }
hval hpbi_posix_uname(void) {
    struct utsname u; if (uname(&u) != 0) RETB(false);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("sysname")), hp_of_str(hp_str_cstr(u.sysname)));
    hp_arr_set(a, hp_of_str(hp_str_lit("nodename")), hp_of_str(hp_str_cstr(u.nodename)));
    hp_arr_set(a, hp_of_str(hp_str_lit("release")), hp_of_str(hp_str_cstr(u.release)));
    hp_arr_set(a, hp_of_str(hp_str_lit("version")), hp_of_str(hp_str_cstr(u.version)));
    hp_arr_set(a, hp_of_str(hp_str_lit("machine")), hp_of_str(hp_str_cstr(u.machine)));
    return hp_of_arr(a);
}
hval hpbi_posix_getrlimit(void) {
    struct rlimit rl; harr *a = hp_arr_new();
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
        hp_arr_set(a, hp_of_str(hp_str_lit("soft openfiles")), hp_of_int((int64_t)rl.rlim_cur));
        hp_arr_set(a, hp_of_str(hp_str_lit("hard openfiles")), hp_of_int((int64_t)rl.rlim_max));
    }
    return hp_of_arr(a);
}
hval hpbi_posix_times(void) {
    struct tms t; clock_t ticks = times(&t);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("ticks")), hp_of_int((int64_t)ticks));
    hp_arr_set(a, hp_of_str(hp_str_lit("utime")), hp_of_int((int64_t)t.tms_utime));
    hp_arr_set(a, hp_of_str(hp_str_lit("stime")), hp_of_int((int64_t)t.tms_stime));
    return hp_of_arr(a);
}
#else
hval hpbi_posix_getpid(void)   { RETI((int64_t)GetCurrentProcessId()); }
hval hpbi_posix_getppid(void)  { RETI(0); }
hval hpbi_posix_getuid(void)   { RETI(0); }
hval hpbi_posix_geteuid(void)  { RETI(0); }
hval hpbi_posix_getgid(void)   { RETI(0); }
hval hpbi_posix_getegid(void)  { RETI(0); }
hval hpbi_posix_getpgrp(void)  { RETI(0); }
hval hpbi_posix_getsid(hval p) { (void)p; RETI(0); }
hval hpbi_posix_getlogin(void) { RETB(false); }
hval hpbi_posix_kill(hval p, hval s) { (void)p; (void)s; RETB(false); }
hval hpbi_posix_isatty(hval fd){ (void)fd; RETB(false); }
hval hpbi_posix_getcwd(void)   { char b[1024]; if (!_getcwd(b, sizeof b)) RETB(false); RETS(hp_str_cstr(b)); }
hval hpbi_posix_access(hval p, hval m){ (void)p; (void)m; RETB(false); }
hval hpbi_posix_mkfifo(hval p, hval m){ (void)p; (void)m; RETB(false); }
hval hpbi_posix_strerror(hval e){ RETS(hp_str_cstr(strerror((int)hp_val_to_int(e)))); }
hval hpbi_posix_errno(void)    { RETI(0); }
hval hpbi_posix_get_last_error(void) { RETI(0); }
hval hpbi_posix_uname(void)    { return hp_of_arr(hp_arr_new()); }
hval hpbi_posix_getrlimit(void){ return hp_of_arr(hp_arr_new()); }
hval hpbi_posix_times(void)    { return hp_of_arr(hp_arr_new()); }
#endif

/* =====================================================================
 * 12. Core, SPL & pcre (15)
 * ===================================================================== */
hval hpbi_preg_last_error(void) { RETI(hp_preg_last_err); }
hval hpbi_preg_last_error_msg(void) { RETS(hp_str_lit(hp_preg_last_err == 0 ? "No error" : "Internal error")); }
hval hpbi_preg_filter(hval pat, hval rep, hval subj) {
    if (subj.tag == HV_ARR) {
        harr *out = hp_arr_new();
        for (size_t i = 0; i < subj.u.a->len; i++) {
            hval r = hpbi_preg_replace(pat, rep, subj.u.a->vals[i]);
            if (r.tag == HV_STR && !hp_val_eq(r, subj.u.a->vals[i])) hp_arr_push(out, r);
        }
        return hp_of_arr(out);
    }
    hval r = hpbi_preg_replace(pat, rep, subj);
    if (r.tag == HV_STR && !hp_val_eq(r, subj)) return r;
    return hp_null;
}

static const char *const HP_LOADED_EXTS[] = {
    "Core", "standard", "ctype", "json", "random", "filter", "hash",
    "pcre", "date", "mbstring", "posix", "SPL", "sqlite3", "mail", "zlib", "iconv",
    "xml", "xmlwriter", "SimpleXML", "libxml", "dom", "fileinfo", "tokenizer", "session",
    "curl", "openssl", "mysqli", "PDO", "Zend OPcache",
    NULL
};

hval hpbi_get_loaded_extensions(void) {
    harr *a = hp_arr_new();
    for (int i = 0; HP_LOADED_EXTS[i]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(HP_LOADED_EXTS[i])));
    return hp_of_arr(a);
}
hval hpbi_extension_loaded(hval namev) {
    hstr *n = hp_std_as_str(namev);
    for (int i = 0; HP_LOADED_EXTS[i]; i++) {
        if (strcasecmp(HP_LOADED_EXTS[i], n->data) == 0) RETB(true);
    }
    RETB(false);
}
hval hpbi_function_exists(hval namev) {
    hstr *n = hp_std_as_str(namev);
    RETB(n && n->len > 0);
}
hval hpbi_spl_object_id(hval obj) {
    RETI((int64_t)(uintptr_t)(obj.tag == HV_OBJ ? obj.u.p : NULL));
}
hval hpbi_spl_object_hash(hval obj) {
    char buf[64];
    snprintf(buf, sizeof buf, "%032llx", (unsigned long long)(uintptr_t)(obj.tag == HV_OBJ ? obj.u.p : NULL));
    RETS(hp_str_cstr(buf));
}
hval hpbi_iterator_to_array(hval v) { return v.tag == HV_ARR ? v : hp_of_arr(hp_arr_new()); }
hval hpbi_iterator_count(hval v)    { RETI(v.tag == HV_ARR ? (int64_t)v.u.a->len : 0); }
hval hpbi_gc_enabled(void)          { RETB(hp_gc_is_enabled); }
hval hpbi_gc_enable(void)           { hp_gc_is_enabled = true; return hp_null; }
hval hpbi_gc_disable(void)          { hp_gc_is_enabled = false; return hp_null; }
hval hpbi_gc_status(void) {
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("runs")), hp_of_int(0));
    hp_arr_set(a, hp_of_str(hp_str_lit("collected")), hp_of_int(0));
    hp_arr_set(a, hp_of_str(hp_str_lit("running")), hp_of_bool(hp_gc_is_enabled));
    return hp_of_arr(a);
}
hval hpbi_zend_version(void) { RETS(hp_str_lit("4.4.0-hphp")); }
