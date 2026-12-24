/* hphp_php_m3.c — Stock PHP stdlib Milestone 3 (241 builtins, zero external libs):
 *   - libxml    (8/8):  error buffer, internal errors, entity loader state
 *   - xml      (22/22): pure C11 streaming XML 1.0 parser + namespaces + struct
 *   - xmlwriter(42/42): pure C11 streaming XML writer (memory + URI)
 *   - SimpleXML (3/3) + dom_import_simplexml (1): recursive-descent tree <-> DOM map
 *   - fileinfo  (6/6):  pure C11 magic-byte MIME detector
 *   - tokenizer (2/2):  pure C11 PHP/HolyPHP lexer & token_name()
 *   - session  (23/23): file-backed session store + serialize/unserialize
 *   - standard (134):   HTTP/headers/cookies/OB, streams/sockets, images/HTML/pipes/
 *                       password/sscanf/fprintf/INI/net/syslog/locale/runtime
 *
 * Included directly at the bottom of hphp_std.c after hphp_php_m2.c.
 */

#if !defined(_WIN32)
#include <arpa/inet.h>
#include <grp.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pwd.h>
#include <signal.h>
#include <sys/ipc.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <syslog.h>
#include <locale.h>
#endif

/* =====================================================================
 * 1. libxml (8/8)
 * ===================================================================== */

#define HP_LIBXML_MAX_ERRS 64
typedef struct {
    int level;
    int code;
    int column;
    char message[256];
    char file[256];
    int line;
} HpLibXmlErr;

static _Thread_local bool g_libxml_use_internal = false;
static _Thread_local bool g_libxml_disable_entity = true;
static _Thread_local int64_t g_libxml_streams_ctx = 0;
static _Thread_local hval g_libxml_entity_loader = { .tag = HV_NULL };
static _Thread_local HpLibXmlErr g_libxml_errs[HP_LIBXML_MAX_ERRS];
static _Thread_local int g_libxml_err_count = 0;

static void hp_libxml_push_err(int level, int code, int line, int col,
                               const char *file, const char *msg) {
    if (g_libxml_err_count >= HP_LIBXML_MAX_ERRS) {
        memmove(&g_libxml_errs[0], &g_libxml_errs[1],
                (HP_LIBXML_MAX_ERRS - 1) * sizeof(HpLibXmlErr));
        g_libxml_err_count = HP_LIBXML_MAX_ERRS - 1;
    }
    HpLibXmlErr *e = &g_libxml_errs[g_libxml_err_count++];
    e->level = level;
    e->code = code;
    e->line = line;
    e->column = col;
    snprintf(e->file, sizeof e->file, "%s", file ? file : "");
    snprintf(e->message, sizeof e->message, "%s", msg ? msg : "");
}

static hval hp_libxml_err_to_val(const HpLibXmlErr *e) {
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("level")), hp_of_int(e->level));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("code")), hp_of_int(e->code));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("column")), hp_of_int(e->column));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("message")), hp_of_str(hp_str_cstr(e->message)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("file")), hp_of_str(hp_str_cstr(e->file)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("line")), hp_of_int(e->line));
    return hp_of_arr(m);
}

hval hpbi_libxml_set_streams_context(hval ctx) {
    g_libxml_streams_ctx = hp_val_to_int(ctx);
    return hp_null;
}

hval hpbi_libxml_use_internal_errors(hval use) {
    bool prev = g_libxml_use_internal;
    if (use.tag != HV_NULL) g_libxml_use_internal = hp_val_to_bool(use);
    RETB(prev);
}

hval hpbi_libxml_get_last_error(void) {
    if (g_libxml_err_count <= 0) RETB(false);
    return hp_libxml_err_to_val(&g_libxml_errs[g_libxml_err_count - 1]);
}

hval hpbi_libxml_get_errors(void) {
    harr *a = hp_arr_new();
    for (int i = 0; i < g_libxml_err_count; i++)
        hp_arr_push_take(a, hp_libxml_err_to_val(&g_libxml_errs[i]));
    return hp_of_arr(a);
}

hval hpbi_libxml_clear_errors(void) {
    g_libxml_err_count = 0;
    return hp_null;
}

hval hpbi_libxml_disable_entity_loader(hval disable) {
    bool prev = g_libxml_disable_entity;
    if (disable.tag != HV_NULL) g_libxml_disable_entity = hp_val_to_bool(disable);
    RETB(prev);
}

hval hpbi_libxml_set_external_entity_loader(hval cb) {
    if (g_libxml_entity_loader.tag != HV_NULL) hp_val_rc_dec(g_libxml_entity_loader);
    g_libxml_entity_loader = cb;
    if (cb.tag != HV_NULL) hp_val_rc_inc(cb);
    RETB(true);
}

hval hpbi_libxml_get_external_entity_loader(void) {
    if (g_libxml_entity_loader.tag == HV_NULL) return hp_null;
    hp_val_rc_inc(g_libxml_entity_loader);
    return g_libxml_entity_loader;
}

/* =====================================================================
 * Shared XML helpers (entity decoding / escaping / case folding)
 * ===================================================================== */

static void hp_xml_append_utf8(Buf *out, uint32_t cp) {
    if (cp < 0x80) {
        hbuf_putc(out, (char)cp);
    } else if (cp < 0x800) {
        hbuf_putc(out, (char)(0xC0 | (cp >> 6)));
        hbuf_putc(out, (char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        hbuf_putc(out, (char)(0xE0 | (cp >> 12)));
        hbuf_putc(out, (char)(0x80 | ((cp >> 6) & 0x3F)));
        hbuf_putc(out, (char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        hbuf_putc(out, (char)(0xF0 | (cp >> 18)));
        hbuf_putc(out, (char)(0x80 | ((cp >> 12) & 0x3F)));
        hbuf_putc(out, (char)(0x80 | ((cp >> 6) & 0x3F)));
        hbuf_putc(out, (char)(0x80 | (cp & 0x3F)));
    }
}

static char *hp_xml_unescape(const char *s, size_t len, size_t *out_len) {
    Buf b; buf_init(&b);
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '&') {
            const char *semi = memchr(s + i + 1, ';', len - i - 1);
            if (semi && (size_t)(semi - (s + i)) <= 16) {
                const char *e = s + i + 1;
                size_t el = (size_t)(semi - e);
                if (el == 2 && memcmp(e, "lt", 2) == 0) { hbuf_putc(&b, '<'); i = (size_t)(semi - s); continue; }
                if (el == 2 && memcmp(e, "gt", 2) == 0) { hbuf_putc(&b, '>'); i = (size_t)(semi - s); continue; }
                if (el == 3 && memcmp(e, "amp", 3) == 0) { hbuf_putc(&b, '&'); i = (size_t)(semi - s); continue; }
                if (el == 4 && memcmp(e, "quot", 4) == 0) { hbuf_putc(&b, '"'); i = (size_t)(semi - s); continue; }
                if (el == 4 && memcmp(e, "apos", 4) == 0) { hbuf_putc(&b, '\''); i = (size_t)(semi - s); continue; }
                if (el >= 2 && e[0] == '#') {
                    uint32_t cp = 0;
                    bool ok = true;
                    if (e[1] == 'x' || e[1] == 'X') {
                        if (el < 3) ok = false;
                        for (size_t k = 2; k < el && ok; k++) {
                            char c = e[k];
                            if (c >= '0' && c <= '9') cp = (cp << 4) | (uint32_t)(c - '0');
                            else if (c >= 'a' && c <= 'f') cp = (cp << 4) | (uint32_t)(c - 'a' + 10);
                            else if (c >= 'A' && c <= 'F') cp = (cp << 4) | (uint32_t)(c - 'A' + 10);
                            else ok = false;
                        }
                    } else {
                        for (size_t k = 1; k < el && ok; k++) {
                            char c = e[k];
                            if (c >= '0' && c <= '9') cp = cp * 10 + (uint32_t)(c - '0');
                            else ok = false;
                        }
                    }
                    if (ok && cp > 0 && cp <= 0x10FFFF) {
                        hp_xml_append_utf8(&b, cp);
                        i = (size_t)(semi - s);
                        continue;
                    }
                }
            }
        }
        hbuf_putc(&b, s[i]);
    }
    if (out_len) *out_len = b.len;
    if (!b.data) { char *z = malloc(1); z[0] = 0; return z; }
    hbuf_putc(&b, '\0');
    if (out_len) *out_len = b.len - 1;
    return b.data;
}

static void hp_xml_escape_into(Buf *out, const char *s, size_t len, bool attr) {
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (c == '&') hbuf_puts(out, "&amp;");
        else if (c == '<') hbuf_puts(out, "&lt;");
        else if (c == '>') hbuf_puts(out, "&gt;");
        else if (attr && c == '"') hbuf_puts(out, "&quot;");
        else hbuf_putc(out, c);
    }
}

static bool hp_xml_is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool hp_xml_is_all_ws(const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) if (!hp_xml_is_ws(s[i])) return false;
    return true;
}

static bool hp_xml_is_name_start(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':' || c >= 0x80;
}

static bool hp_xml_is_name_char(unsigned char c) {
    return hp_xml_is_name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

static char *hp_xml_fold(const char *s, size_t len, bool fold) {
    char *r = malloc(len + 1);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        r[i] = (fold && c >= 'a' && c <= 'z') ? (char)(c - 32) : (char)c;
    }
    r[len] = 0;
    return r;
}

/* =====================================================================
 * 2. xml (22/22) — Pure C11 streaming XML 1.0 parser
 * ===================================================================== */

#define HP_XML_MAX_PARSERS 32
#define HP_XML_MAX_DEPTH 128
#define HP_XML_MAX_NS 64

typedef struct {
    char prefix[64];
    char uri[256];
    int depth;
} HpXmlNs;

typedef struct {
    bool used;
    bool case_fold;
    bool skip_white;
    bool use_ns;
    char ns_sep[16];
    char encoding[32];
    int err_code;
    int line;
    int col;
    size_t byte_index;
    char stack[HP_XML_MAX_DEPTH][128];
    int depth;
    HpXmlNs ns[HP_XML_MAX_NS];
    int ns_count;
    hval obj;
    hval h_start;
    hval h_end;
    hval h_cdata;
    hval h_pi;
    hval h_default;
    hval h_unparsed;
    hval h_notation;
    hval h_extref;
    hval h_ns_start;
    hval h_ns_end;
    Buf pending;
    /* Optional struct builder state */
    bool collect_struct;
    harr *struct_vals;
    harr *struct_idx;
} HpXmlParser;

static HpXmlParser g_xml_parsers[HP_XML_MAX_PARSERS];

static HpXmlParser *hp_xml_get_parser(hval pv) {
    int64_t id = hp_val_to_int(pv);
    if (id <= 0 || id >= HP_XML_MAX_PARSERS || !g_xml_parsers[id].used) return NULL;
    return &g_xml_parsers[id];
}

static void hp_xml_set_cb(hval *slot, hval cb) {
    if (slot->tag != HV_NULL) hp_val_rc_dec(*slot);
    *slot = cb;
    if (cb.tag != HV_NULL) hp_val_rc_inc(cb);
}

static void hp_xml_call_cb(hval cb, int nargs, hval *args) {
    if (cb.tag != HV_CLO) return;
    for (int i = 0; i < nargs; i++) hp_val_rc_inc(args[i]);
    hval r = hp_closure_call(cb.u.p, nargs, args);
    hp_val_rc_dec(r);
}

static void hp_xml_track_pos(HpXmlParser *p, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        p->byte_index++;
        if (s[i] == '\n') { p->line++; p->col = 1; }
        else p->col++;
    }
}

static const char *hp_xml_ns_lookup(HpXmlParser *p, const char *prefix) {
    for (int i = p->ns_count - 1; i >= 0; i--) {
        if (strcmp(p->ns[i].prefix, prefix) == 0) return p->ns[i].uri;
    }
    return NULL;
}

static void hp_xml_ns_apply(HpXmlParser *p, const char *raw_name, size_t rlen,
                            Buf *out, bool is_attr) {
    const char *colon = memchr(raw_name, ':', rlen);
    if (!p->use_ns) {
        char *f = hp_xml_fold(raw_name, rlen, p->case_fold);
        hbuf_puts(out, f);
        free(f);
        return;
    }
    if (colon) {
        size_t plen = (size_t)(colon - raw_name);
        char pref[64];
        if (plen >= sizeof pref) plen = sizeof pref - 1;
        memcpy(pref, raw_name, plen); pref[plen] = 0;
        const char *uri = hp_xml_ns_lookup(p, pref);
        if (uri && *uri) {
            hbuf_puts(out, uri);
            hbuf_puts(out, p->ns_sep);
            char *loc = hp_xml_fold(colon + 1, rlen - plen - 1, p->case_fold);
            hbuf_puts(out, loc);
            free(loc);
            return;
        }
    } else if (!is_attr) {
        const char *uri = hp_xml_ns_lookup(p, "");
        if (uri && *uri) {
            hbuf_puts(out, uri);
            hbuf_puts(out, p->ns_sep);
            char *loc = hp_xml_fold(raw_name, rlen, p->case_fold);
            hbuf_puts(out, loc);
            free(loc);
            return;
        }
    }
    char *f = hp_xml_fold(raw_name, rlen, p->case_fold);
    hbuf_puts(out, f);
    free(f);
}

static void hp_xml_record_struct(HpXmlParser *p, const char *tag, const char *type,
                                 int level, harr *attrs, const char *val, size_t vlen) {
    if (!p->collect_struct || !p->struct_vals) return;
    harr *entry = hp_arr_new();
    hp_arr_set_take(entry, hp_of_str(hp_str_lit("tag")), hp_of_str(hp_str_cstr(tag)));
    hp_arr_set_take(entry, hp_of_str(hp_str_lit("type")), hp_of_str(hp_str_cstr(type)));
    hp_arr_set_take(entry, hp_of_str(hp_str_lit("level")), hp_of_int(level));
    if (attrs && attrs->len > 0) {
        hp_val_rc_inc(hp_of_arr(attrs));
        hp_arr_set_take(entry, hp_of_str(hp_str_lit("attributes")), hp_of_arr(attrs));
    }
    if (val && vlen > 0) {
        hp_arr_set_take(entry, hp_of_str(hp_str_lit("value")), hp_of_str(hp_str_new(val, vlen)));
    }
    size_t idx = p->struct_vals->len;
    hp_arr_push_take(p->struct_vals, hp_of_arr(entry));
    if (p->struct_idx) {
        hval key = hp_of_str(hp_str_cstr(tag));
        hval cur = hp_arr_get(p->struct_idx, key);
        if (cur.tag == HV_ARR) {
            hp_arr_push_take(cur.u.a, hp_of_int((int64_t)idx));
        } else {
            harr *list = hp_arr_new();
            hp_arr_push_take(list, hp_of_int((int64_t)idx));
            hp_arr_set_take(p->struct_idx, key, hp_of_arr(list));
        }
    }
}

static int hp_xml_alloc_parser(bool use_ns, const char *enc, const char *sep) {
    for (int i = 1; i < HP_XML_MAX_PARSERS; i++) {
        if (!g_xml_parsers[i].used) {
            HpXmlParser *p = &g_xml_parsers[i];
            memset(p, 0, sizeof *p);
            p->used = true;
            p->case_fold = true;
            p->skip_white = false;
            p->use_ns = use_ns;
            p->line = 1;
            p->col = 1;
            snprintf(p->ns_sep, sizeof p->ns_sep, "%s", sep ? sep : ":");
            snprintf(p->encoding, sizeof p->encoding, "%s", (enc && *enc) ? enc : "UTF-8");
            p->obj = hp_null;
            p->h_start = hp_null; p->h_end = hp_null; p->h_cdata = hp_null;
            p->h_pi = hp_null; p->h_default = hp_null; p->h_unparsed = hp_null;
            p->h_notation = hp_null; p->h_extref = hp_null;
            p->h_ns_start = hp_null; p->h_ns_end = hp_null;
            buf_init(&p->pending);
            return i;
        }
    }
    return 0;
}

hval hpbi_xml_parser_create(hval encv) {
    const char *enc = encv.tag == HV_NULL ? "UTF-8" : hp_std_as_str(encv)->data;
    int id = hp_xml_alloc_parser(false, enc, ":");
    if (!id) RETB(false);
    RETI(id);
}

hval hpbi_xml_parser_create_ns(hval encv, hval sepv) {
    const char *enc = encv.tag == HV_NULL ? "UTF-8" : hp_std_as_str(encv)->data;
    const char *sep = sepv.tag == HV_NULL ? ":" : hp_std_as_str(sepv)->data;
    int id = hp_xml_alloc_parser(true, enc, sep);
    if (!id) RETB(false);
    RETI(id);
}

hval hpbi_xml_set_object(hval pv, hval obj) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->obj, obj);
    RETB(true);
}

hval hpbi_xml_set_element_handler(hval pv, hval start, hval end) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_start, start);
    hp_xml_set_cb(&p->h_end, end);
    RETB(true);
}

hval hpbi_xml_set_character_data_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_cdata, cb);
    RETB(true);
}

hval hpbi_xml_set_processing_instruction_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_pi, cb);
    RETB(true);
}

hval hpbi_xml_set_default_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_default, cb);
    RETB(true);
}

hval hpbi_xml_set_unparsed_entity_decl_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_unparsed, cb);
    RETB(true);
}

hval hpbi_xml_set_notation_decl_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_notation, cb);
    RETB(true);
}

hval hpbi_xml_set_external_entity_ref_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_extref, cb);
    RETB(true);
}

hval hpbi_xml_set_start_namespace_decl_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_ns_start, cb);
    RETB(true);
}

hval hpbi_xml_set_end_namespace_decl_handler(hval pv, hval cb) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->h_ns_end, cb);
    RETB(true);
}

static void hp_xml_emit_cdata(HpXmlParser *p, hval pv, const char *s, size_t len) {
    if (len == 0) return;
    if (p->skip_white && hp_xml_is_all_ws(s, len)) return;
    if (p->h_cdata.tag == HV_CLO) {
        hval dv = hp_of_str(hp_str_new(s, len));
        hval args[2] = { pv, dv };
        hp_xml_call_cb(p->h_cdata, 2, args);
        hp_val_rc_dec(dv);
    }
    if (p->collect_struct && p->struct_vals && p->struct_vals->len > 0 && !hp_xml_is_all_ws(s, len)) {
        hval last = p->struct_vals->vals[p->struct_vals->len - 1];
        if (last.tag == HV_ARR) {
            hval cur = hp_arr_get(last.u.a, hp_of_str(hp_str_lit("value")));
            if (cur.tag == HV_STR) {
                hstr *cat = hp_str_concat2(cur.u.s, hp_str_new(s, len));
                hp_arr_set_take(last.u.a, hp_of_str(hp_str_lit("value")), hp_of_str(cat));
            } else {
                hp_arr_set_take(last.u.a, hp_of_str(hp_str_lit("value")), hp_of_str(hp_str_new(s, len)));
            }
        }
    }
}

static void hp_xml_fail(HpXmlParser *p, int code, const char *msg) {
    p->err_code = code;
    hp_libxml_push_err(3, code, p->line, p->col, "", msg);
}

static bool hp_xml_parse_buf(HpXmlParser *p, hval pv, const char *data, size_t len, bool is_final) {
    if (p->err_code != 0) return false;
    hbuf_write(&p->pending, data, len);
    const char *s = p->pending.data ? p->pending.data : "";
    size_t n = p->pending.len;
    size_t pos = 0;

    while (pos < n) {
        if (s[pos] != '<') {
            size_t start = pos;
            while (pos < n && s[pos] != '<') pos++;
            hp_xml_track_pos(p, s + start, pos - start);
            size_t ulen = 0;
            char *un = hp_xml_unescape(s + start, pos - start, &ulen);
            hp_xml_emit_cdata(p, pv, un, ulen);
            free(un);
            continue;
        }
        if (pos + 1 >= n) {
            if (!is_final) break;
            hp_xml_fail(p, 3, "no element found");
            return false;
        }
        /* Comment <!-- ... --> */
        if (pos + 4 <= n && memcmp(s + pos, "<!--", 4) == 0) {
            const char *end = NULL;
            for (size_t k = pos + 4; k + 3 <= n; k++) {
                if (memcmp(s + k, "-->", 3) == 0) { end = s + k; break; }
            }
            if (!end) {
                if (!is_final) break;
                hp_xml_fail(p, 1, "unclosed comment");
                return false;
            }
            size_t adv = (size_t)((end + 3) - (s + pos));
            hp_xml_track_pos(p, s + pos, adv);
            if (p->h_default.tag == HV_CLO) {
                hval dv = hp_of_str(hp_str_new(s + pos, adv));
                hval args[2] = { pv, dv };
                hp_xml_call_cb(p->h_default, 2, args);
                hp_val_rc_dec(dv);
            }
            pos += adv;
            continue;
        }
        /* CDATA <![CDATA[ ... ]]> */
        if (pos + 9 <= n && memcmp(s + pos, "<![CDATA[", 9) == 0) {
            const char *end = NULL;
            for (size_t k = pos + 9; k + 3 <= n; k++) {
                if (memcmp(s + k, "]]>", 3) == 0) { end = s + k; break; }
            }
            if (!end) {
                if (!is_final) break;
                hp_xml_fail(p, 1, "unclosed CDATA section");
                return false;
            }
            size_t clen = (size_t)(end - (s + pos + 9));
            size_t adv = (size_t)((end + 3) - (s + pos));
            hp_xml_track_pos(p, s + pos, adv);
            hp_xml_emit_cdata(p, pv, s + pos + 9, clen);
            pos += adv;
            continue;
        }
        /* Processing instruction <?target ... ?> */
        if (s[pos + 1] == '?') {
            const char *end = NULL;
            for (size_t k = pos + 2; k + 2 <= n; k++) {
                if (s[k] == '?' && s[k + 1] == '>') { end = s + k; break; }
            }
            if (!end) {
                if (!is_final) break;
                hp_xml_fail(p, 1, "unclosed processing instruction");
                return false;
            }
            size_t ts = pos + 2;
            size_t te = ts;
            while (s + te < end && !hp_xml_is_ws(s[te])) te++;
            size_t ds = te;
            while (s + ds < end && hp_xml_is_ws(s[ds])) ds++;
            size_t adv = (size_t)((end + 2) - (s + pos));
            hp_xml_track_pos(p, s + pos, adv);
            if (!(te - ts == 3 && strncasecmp(s + ts, "xml", 3) == 0)) {
                if (p->h_pi.tag == HV_CLO) {
                    hval tv = hp_of_str(hp_str_new(s + ts, te - ts));
                    hval dv = hp_of_str(hp_str_new(s + ds, (size_t)(end - (s + ds))));
                    hval args[3] = { pv, tv, dv };
                    hp_xml_call_cb(p->h_pi, 3, args);
                    hp_val_rc_dec(tv); hp_val_rc_dec(dv);
                }
            } else if (p->h_default.tag == HV_CLO) {
                hval dv = hp_of_str(hp_str_new(s + pos, adv));
                hval args[2] = { pv, dv };
                hp_xml_call_cb(p->h_default, 2, args);
                hp_val_rc_dec(dv);
            }
            pos += adv;
            continue;
        }
        /* DOCTYPE / declaration <! ... > */
        if (s[pos + 1] == '!') {
            size_t k = pos + 2;
            int bd = 0;
            char q = 0;
            while (k < n) {
                char c = s[k];
                if (q) { if (c == q) q = 0; }
                else if (c == '"' || c == '\'') q = c;
                else if (c == '[') bd++;
                else if (c == ']') bd--;
                else if (c == '>' && bd <= 0) break;
                k++;
            }
            if (k >= n) {
                if (!is_final) break;
                hp_xml_fail(p, 1, "unclosed declaration");
                return false;
            }
            size_t adv = (k + 1) - pos;
            hp_xml_track_pos(p, s + pos, adv);
            if (p->h_default.tag == HV_CLO) {
                hval dv = hp_of_str(hp_str_new(s + pos, adv));
                hval args[2] = { pv, dv };
                hp_xml_call_cb(p->h_default, 2, args);
                hp_val_rc_dec(dv);
            }
            pos += adv;
            continue;
        }
        /* Wait for closing '>' of tag */
        size_t gt = pos + 1;
        char q = 0;
        while (gt < n) {
            char c = s[gt];
            if (q) { if (c == q) q = 0; }
            else if (c == '"' || c == '\'') q = c;
            else if (c == '>') break;
            gt++;
        }
        if (gt >= n) {
            if (!is_final) break;
            hp_xml_fail(p, 2, "unclosed token");
            return false;
        }
        size_t tag_adv = (gt + 1) - pos;
        /* Closing tag </name> */
        if (s[pos + 1] == '/') {
            size_t ns = pos + 2;
            while (ns < gt && hp_xml_is_ws(s[ns])) ns++;
            size_t ne = ns;
            while (ne < gt && hp_xml_is_name_char((unsigned char)s[ne])) ne++;
            if (ne == ns) { hp_xml_fail(p, 2, "syntax error in closing tag"); return false; }
            char raw_end[128];
            size_t rel = ne - ns; if (rel >= sizeof raw_end) rel = sizeof raw_end - 1;
            memcpy(raw_end, s + ns, rel); raw_end[rel] = 0;
            if (p->depth <= 0 || strcmp(p->stack[p->depth - 1], raw_end) != 0) {
                hp_xml_fail(p, 7, "mismatched tag");
                return false;
            }
            Buf ename; buf_init(&ename);
            hp_xml_ns_apply(p, raw_end, rel, &ename, false);
            const char *en = ename.data ? ename.data : "";
            int cur_depth = p->depth;
            p->depth--;
            hp_xml_track_pos(p, s + pos, tag_adv);
            if (p->h_end.tag == HV_CLO) {
                hval nv = hp_of_str(hp_str_cstr(en));
                hval args[2] = { pv, nv };
                hp_xml_call_cb(p->h_end, 2, args);
                hp_val_rc_dec(nv);
            }
            hp_xml_record_struct(p, en, "close", cur_depth, NULL, NULL, 0);
            while (p->ns_count > 0 && p->ns[p->ns_count - 1].depth > p->depth) {
                p->ns_count--;
                if (p->h_ns_end.tag == HV_CLO) {
                    hval prefv = hp_of_str(hp_str_cstr(p->ns[p->ns_count].prefix));
                    hval args[2] = { pv, prefv };
                    hp_xml_call_cb(p->h_ns_end, 2, args);
                    hp_val_rc_dec(prefv);
                }
            }
            buf_free(&ename);
            pos = gt + 1;
            continue;
        }
        /* Start or self-closing tag */
        size_t ns = pos + 1;
        if (!hp_xml_is_name_start((unsigned char)s[ns])) {
            hp_xml_fail(p, 4, "not well-formed (invalid token)");
            return false;
        }
        size_t ne = ns;
        while (ne < gt && hp_xml_is_name_char((unsigned char)s[ne])) ne++;
        char raw_tag[128];
        size_t rtl = ne - ns; if (rtl >= sizeof raw_tag) rtl = sizeof raw_tag - 1;
        memcpy(raw_tag, s + ns, rtl); raw_tag[rtl] = 0;

        bool self_close = false;
        size_t tend = gt;
        while (tend > ne && hp_xml_is_ws(s[tend - 1])) tend--;
        if (tend > ne && s[tend - 1] == '/') { self_close = true; tend--; }

        /* Parse attributes */
        typedef struct { char *k; char *v; size_t vl; } RawAttr;
        RawAttr rattrs[64];
        int nattrs = 0;
        size_t ap = ne;
        while (ap < tend) {
            while (ap < tend && hp_xml_is_ws(s[ap])) ap++;
            if (ap >= tend) break;
            size_t ks = ap;
            while (ap < tend && s[ap] != '=' && !hp_xml_is_ws(s[ap])) ap++;
            size_t ke = ap;
            if (ke == ks) { hp_xml_fail(p, 4, "invalid attribute name"); return false; }
            while (ap < tend && hp_xml_is_ws(s[ap])) ap++;
            if (ap >= tend || s[ap] != '=') { hp_xml_fail(p, 4, "missing '=' in attribute"); return false; }
            ap++;
            while (ap < tend && hp_xml_is_ws(s[ap])) ap++;
            if (ap >= tend || (s[ap] != '"' && s[ap] != '\'')) {
                hp_xml_fail(p, 4, "attribute value must be quoted");
                return false;
            }
            char aq = s[ap++];
            size_t vs = ap;
            while (ap < tend && s[ap] != aq) ap++;
            if (ap >= tend) { hp_xml_fail(p, 4, "unclosed attribute value"); return false; }
            size_t ve = ap++;
            char *kcopy = malloc(ke - ks + 1);
            memcpy(kcopy, s + ks, ke - ks); kcopy[ke - ks] = 0;
            size_t uvl = 0;
            char *vcopy = hp_xml_unescape(s + vs, ve - vs, &uvl);
            if (p->use_ns && (strcmp(kcopy, "xmlns") == 0 || strncmp(kcopy, "xmlns:", 6) == 0)) {
                const char *pref = (kcopy[5] == ':') ? kcopy + 6 : "";
                if (p->ns_count < HP_XML_MAX_NS) {
                    HpXmlNs *ns_e = &p->ns[p->ns_count++];
                    snprintf(ns_e->prefix, sizeof ns_e->prefix, "%s", pref);
                    snprintf(ns_e->uri, sizeof ns_e->uri, "%.*s", (int)uvl, vcopy);
                    ns_e->depth = p->depth + 1;
                }
                if (p->h_ns_start.tag == HV_CLO) {
                    hval prefv = hp_of_str(hp_str_cstr(pref));
                    hval uriv = hp_of_str(hp_str_new(vcopy, uvl));
                    hval args[3] = { pv, prefv, uriv };
                    hp_xml_call_cb(p->h_ns_start, 3, args);
                    hp_val_rc_dec(prefv); hp_val_rc_dec(uriv);
                }
                free(kcopy); free(vcopy);
            } else if (nattrs < 64) {
                rattrs[nattrs].k = kcopy;
                rattrs[nattrs].v = vcopy;
                rattrs[nattrs].vl = uvl;
                nattrs++;
            } else {
                free(kcopy); free(vcopy);
            }
        }

        Buf ename; buf_init(&ename);
        hp_xml_ns_apply(p, raw_tag, rtl, &ename, false);
        const char *en = ename.data ? ename.data : "";
        harr *amap = hp_arr_new();
        for (int i = 0; i < nattrs; i++) {
            Buf ak; buf_init(&ak);
            hp_xml_ns_apply(p, rattrs[i].k, strlen(rattrs[i].k), &ak, true);
            hp_arr_set_take(amap, hp_of_str(hp_str_cstr(ak.data ? ak.data : "")),
                            hp_of_str(hp_str_new(rattrs[i].v, rattrs[i].vl)));
            buf_free(&ak);
            free(rattrs[i].k);
            free(rattrs[i].v);
        }

        if (p->depth < HP_XML_MAX_DEPTH) {
            snprintf(p->stack[p->depth++], sizeof p->stack[0], "%s", raw_tag);
        }
        int cur_depth = p->depth;
        hp_xml_track_pos(p, s + pos, tag_adv);
        if (p->h_start.tag == HV_CLO) {
            hval nv = hp_of_str(hp_str_cstr(en));
            hval av = hp_of_arr(amap);
            hval args[3] = { pv, nv, av };
            hp_xml_call_cb(p->h_start, 3, args);
            hp_val_rc_dec(nv);
        }
        hp_xml_record_struct(p, en, self_close ? "complete" : "open", cur_depth, amap, NULL, 0);
        if (self_close) {
            p->depth--;
            if (p->h_end.tag == HV_CLO) {
                hval nv = hp_of_str(hp_str_cstr(en));
                hval args[2] = { pv, nv };
                hp_xml_call_cb(p->h_end, 2, args);
                hp_val_rc_dec(nv);
            }
            while (p->ns_count > 0 && p->ns[p->ns_count - 1].depth > p->depth) {
                p->ns_count--;
                if (p->h_ns_end.tag == HV_CLO) {
                    hval prefv = hp_of_str(hp_str_cstr(p->ns[p->ns_count].prefix));
                    hval args[2] = { pv, prefv };
                    hp_xml_call_cb(p->h_ns_end, 2, args);
                    hp_val_rc_dec(prefv);
                }
            }
        }
        hp_val_rc_dec(hp_of_arr(amap));
        buf_free(&ename);
        pos = gt + 1;
    }

    if (pos > 0) {
        size_t rem = p->pending.len - pos;
        if (rem > 0) memmove(p->pending.data, p->pending.data + pos, rem);
        p->pending.len = rem;
        if (p->pending.data) p->pending.data[rem] = 0;
    }
    if (is_final && p->depth > 0) {
        hp_xml_fail(p, 5, "unclosed element");
        return false;
    }
    return true;
}

hval hpbi_xml_parse(hval pv, hval datav, hval is_finalv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETI(0);
    hstr *d = hp_std_as_str(datav);
    bool fin = is_finalv.tag == HV_NULL ? false : hp_val_to_bool(is_finalv);
    RETI(hp_xml_parse_buf(p, pv, d->data, d->len, fin) ? 1 : 0);
}

hval hpbi_xml_parse_into_struct(hval pv, hval datav, hval values_out, hval index_out) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETI(0);
    hstr *d = hp_std_as_str(datav);
    p->collect_struct = true;
    p->struct_vals = hp_arr_new();
    p->struct_idx = hp_arr_new();
    bool ok = hp_xml_parse_buf(p, pv, d->data, d->len, true);
    p->collect_struct = false;
    /* When caller passed 2 args (no by-ref targets), return ["values"=>..., "index"=>...] */
    if (values_out.tag == HV_NULL && index_out.tag == HV_NULL) {
        harr *ret = hp_arr_new();
        hp_arr_set_take(ret, hp_of_str(hp_str_lit("values")), hp_of_arr(p->struct_vals));
        hp_arr_set_take(ret, hp_of_str(hp_str_lit("index")), hp_of_arr(p->struct_idx));
        p->struct_vals = NULL; p->struct_idx = NULL;
        return hp_of_arr(ret);
    }
    /* If caller passed arrays, append into them in-place (array handle semantics) */
    if (values_out.tag == HV_ARR) {
        for (size_t i = 0; i < p->struct_vals->len; i++) {
            hp_val_rc_inc(p->struct_vals->vals[i]);
            hp_arr_push_take(values_out.u.a, p->struct_vals->vals[i]);
        }
    }
    if (index_out.tag == HV_ARR) {
        for (size_t i = 0; i < p->struct_idx->len; i++) {
            hval k = p->struct_idx->is_map ? p->struct_idx->keys[i] : hp_of_int((int64_t)i);
            hp_val_rc_inc(k);
            hp_val_rc_inc(p->struct_idx->vals[i]);
            hp_arr_set_take(index_out.u.a, k, p->struct_idx->vals[i]);
        }
    }
    hp_val_rc_dec(hp_of_arr(p->struct_vals));
    hp_val_rc_dec(hp_of_arr(p->struct_idx));
    p->struct_vals = NULL; p->struct_idx = NULL;
    RETI(ok ? 1 : 0);
}

hval hpbi_xml_get_error_code(hval pv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    RETI(p ? p->err_code : 0);
}

hval hpbi_xml_error_string(hval codev) {
    int c = (int)hp_val_to_int(codev);
    const char *m = "Unknown XML error";
    switch (c) {
    case 0: m = "No error"; break;
    case 1: m = "out of memory / syntax"; break;
    case 2: m = "syntax error"; break;
    case 3: m = "no element found"; break;
    case 4: m = "not well-formed (invalid token)"; break;
    case 5: m = "unclosed token"; break;
    case 6: m = "partial character"; break;
    case 7: m = "mismatched tag"; break;
    case 8: m = "duplicate attribute"; break;
    case 9: m = "junk after document element"; break;
    default: break;
    }
    RETS(hp_str_cstr(m));
}

hval hpbi_xml_get_current_line_number(hval pv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    RETI(p ? p->line : 0);
}

hval hpbi_xml_get_current_column_number(hval pv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    RETI(p ? p->col : 0);
}

hval hpbi_xml_get_current_byte_index(hval pv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    RETI(p ? (int64_t)p->byte_index : 0);
}

hval hpbi_xml_parser_free(hval pv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    hp_xml_set_cb(&p->obj, hp_null);
    hp_xml_set_cb(&p->h_start, hp_null);
    hp_xml_set_cb(&p->h_end, hp_null);
    hp_xml_set_cb(&p->h_cdata, hp_null);
    hp_xml_set_cb(&p->h_pi, hp_null);
    hp_xml_set_cb(&p->h_default, hp_null);
    hp_xml_set_cb(&p->h_unparsed, hp_null);
    hp_xml_set_cb(&p->h_notation, hp_null);
    hp_xml_set_cb(&p->h_extref, hp_null);
    hp_xml_set_cb(&p->h_ns_start, hp_null);
    hp_xml_set_cb(&p->h_ns_end, hp_null);
    buf_free(&p->pending);
    p->used = false;
    RETB(true);
}

hval hpbi_xml_parser_set_option(hval pv, hval optv, hval valv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    int opt = (int)hp_val_to_int(optv);
    if (opt == 1) { p->case_fold = hp_val_to_bool(valv); RETB(true); }
    if (opt == 2) { snprintf(p->encoding, sizeof p->encoding, "%s", hp_std_as_str(valv)->data); RETB(true); }
    if (opt == 4) { p->skip_white = hp_val_to_bool(valv); RETB(true); }
    RETB(false);
}

hval hpbi_xml_parser_get_option(hval pv, hval optv) {
    HpXmlParser *p = hp_xml_get_parser(pv);
    if (!p) RETB(false);
    int opt = (int)hp_val_to_int(optv);
    if (opt == 1) RETI(p->case_fold ? 1 : 0);
    if (opt == 2) RETS(hp_str_cstr(p->encoding));
    if (opt == 4) RETI(p->skip_white ? 1 : 0);
    RETB(false);
}

/* =====================================================================
 * 3. xmlwriter (42/42) — Pure C11 streaming XML writer
 * ===================================================================== */

#define HP_XW_MAX 32
#define HP_XW_MAX_DEPTH 128

typedef struct {
    char name[128];
    bool has_child;
    bool has_text;
} HpXwEl;

typedef struct {
    bool used;
    Buf out;
    FILE *fp;
    bool indent;
    char indent_str[32];
    HpXwEl stack[HP_XW_MAX_DEPTH];
    int depth;
    bool in_open_tag;
    bool in_attr;
    bool in_cdata;
    bool in_comment;
    bool in_pi;
    bool in_dtd;
    bool in_dtd_sub;
    bool doc_started;
} HpXmlWriter;

static HpXmlWriter g_xml_writers[HP_XW_MAX];

static HpXmlWriter *hp_xw_get(hval wv) {
    int64_t id = hp_val_to_int(wv);
    if (id <= 0 || id >= HP_XW_MAX || !g_xml_writers[id].used) return NULL;
    return &g_xml_writers[id];
}

static void hp_xw_indent(HpXmlWriter *w, int level) {
    if (!w->indent) return;
    if (w->out.len > 0 && w->out.data[w->out.len - 1] != '\n') hbuf_putc(&w->out, '\n');
    for (int i = 0; i < level; i++) hbuf_puts(&w->out, w->indent_str);
}

static void hp_xw_close_attr(HpXmlWriter *w) {
    if (w->in_attr) { hbuf_putc(&w->out, '"'); w->in_attr = false; }
}

static void hp_xw_close_open_tag(HpXmlWriter *w) {
    hp_xw_close_attr(w);
    if (w->in_open_tag) {
        hbuf_putc(&w->out, '>');
        w->in_open_tag = false;
    }
}

static int hp_xw_alloc(FILE *fp) {
    for (int i = 1; i < HP_XW_MAX; i++) {
        if (!g_xml_writers[i].used) {
            HpXmlWriter *w = &g_xml_writers[i];
            memset(w, 0, sizeof *w);
            w->used = true;
            w->fp = fp;
            snprintf(w->indent_str, sizeof w->indent_str, " ");
            buf_init(&w->out);
            return i;
        }
    }
    return 0;
}

hval hpbi_xmlwriter_open_memory(void) {
    int id = hp_xw_alloc(NULL);
    if (!id) RETB(false);
    RETI(id);
}

hval hpbi_xmlwriter_open_uri(hval uriv) {
    hstr *u = hp_std_as_str(uriv);
    FILE *fp = fopen(u->data, "wb");
    if (!fp) RETB(false);
    int id = hp_xw_alloc(fp);
    if (!id) { fclose(fp); RETB(false); }
    RETI(id);
}

hval hpbi_xmlwriter_set_indent(hval wv, hval flagv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    w->indent = hp_val_to_bool(flagv); RETB(true);
}

hval hpbi_xmlwriter_set_indent_string(hval wv, hval sv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    snprintf(w->indent_str, sizeof w->indent_str, "%s", hp_std_as_str(sv)->data);
    RETB(true);
}

hval hpbi_xmlwriter_start_document(hval wv, hval verv, hval encv, hval standalonev) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    const char *ver = verv.tag == HV_NULL ? "1.0" : hp_std_as_str(verv)->data;
    hbuf_printf(&w->out, "<?xml version=\"%s\"", ver);
    if (encv.tag != HV_NULL && hp_std_as_str(encv)->len > 0)
        hbuf_printf(&w->out, " encoding=\"%s\"", hp_std_as_str(encv)->data);
    if (standalonev.tag != HV_NULL && hp_std_as_str(standalonev)->len > 0)
        hbuf_printf(&w->out, " standalone=\"%s\"", hp_std_as_str(standalonev)->data);
    hbuf_puts(&w->out, "?>\n");
    w->doc_started = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_document(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    if (w->in_comment) { hbuf_puts(&w->out, "-->"); w->in_comment = false; }
    if (w->in_cdata) { hbuf_puts(&w->out, "]]>"); w->in_cdata = false; }
    if (w->in_pi) { hbuf_puts(&w->out, "?>"); w->in_pi = false; }
    while (w->depth > 0) {
        if (w->in_open_tag) {
            hp_xw_close_attr(w);
            hbuf_puts(&w->out, "/>");
            w->in_open_tag = false;
            w->depth--;
        } else {
            w->depth--;
            if (w->indent && w->stack[w->depth].has_child && !w->stack[w->depth].has_text)
                hp_xw_indent(w, w->depth);
            hbuf_printf(&w->out, "</%s>", w->stack[w->depth].name);
        }
    }
    if (w->indent) hbuf_putc(&w->out, '\n');
    RETB(true);
}

hval hpbi_xmlwriter_start_element(hval wv, hval namev) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    if (w->depth >= HP_XW_MAX_DEPTH) RETB(false);
    hp_xw_close_open_tag(w);
    if (w->depth > 0) w->stack[w->depth - 1].has_child = true;
    if (w->indent && (w->depth > 0 || w->out.len > 0)) hp_xw_indent(w, w->depth);
    hstr *n = hp_std_as_str(namev);
    hbuf_putc(&w->out, '<');
    hbuf_write(&w->out, n->data, n->len);
    HpXwEl *el = &w->stack[w->depth++];
    snprintf(el->name, sizeof el->name, "%.*s", (int)n->len, n->data);
    el->has_child = false;
    el->has_text = false;
    w->in_open_tag = true;
    RETB(true);
}

hval hpbi_xmlwriter_start_element_ns(hval wv, hval prefv, hval namev, hval uriv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    if (w->depth >= HP_XW_MAX_DEPTH) RETB(false);
    const char *pref = prefv.tag == HV_NULL ? "" : hp_std_as_str(prefv)->data;
    const char *name = hp_std_as_str(namev)->data;
    const char *uri = uriv.tag == HV_NULL ? "" : hp_std_as_str(uriv)->data;
    char qn[128];
    if (*pref) snprintf(qn, sizeof qn, "%s:%s", pref, name);
    else snprintf(qn, sizeof qn, "%s", name);
    hp_xw_close_open_tag(w);
    if (w->depth > 0) w->stack[w->depth - 1].has_child = true;
    if (w->indent && (w->depth > 0 || w->out.len > 0)) hp_xw_indent(w, w->depth);
    hbuf_printf(&w->out, "<%s", qn);
    if (*uri) {
        if (*pref) hbuf_printf(&w->out, " xmlns:%s=\"", pref);
        else hbuf_puts(&w->out, " xmlns=\"");
        hp_xml_escape_into(&w->out, uri, strlen(uri), true);
        hbuf_putc(&w->out, '"');
    }
    HpXwEl *el = &w->stack[w->depth++];
    snprintf(el->name, sizeof el->name, "%s", qn);
    el->has_child = false;
    el->has_text = false;
    w->in_open_tag = true;
    RETB(true);
}

static bool hp_xw_end_el(HpXmlWriter *w, bool force_full) {
    if (w->depth <= 0) return false;
    hp_xw_close_attr(w);
    w->depth--;
    if (w->in_open_tag) {
        w->in_open_tag = false;
        if (force_full) hbuf_printf(&w->out, "></%s>", w->stack[w->depth].name);
        else hbuf_puts(&w->out, "/>");
    } else {
        if (w->indent && w->stack[w->depth].has_child && !w->stack[w->depth].has_text)
            hp_xw_indent(w, w->depth);
        hbuf_printf(&w->out, "</%s>", w->stack[w->depth].name);
    }
    return true;
}

hval hpbi_xmlwriter_end_element(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    RETB(hp_xw_end_el(w, false));
}

hval hpbi_xmlwriter_full_end_element(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    RETB(hp_xw_end_el(w, true));
}

hval hpbi_xmlwriter_write_element(hval wv, hval namev, hval contv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_element(wv, namev))) RETB(false);
    if (contv.tag != HV_NULL) hpbi_xmlwriter_text(wv, contv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_element(wv)));
}

hval hpbi_xmlwriter_write_element_ns(hval wv, hval prefv, hval namev, hval uriv, hval contv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_element_ns(wv, prefv, namev, uriv))) RETB(false);
    if (contv.tag != HV_NULL) hpbi_xmlwriter_text(wv, contv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_element(wv)));
}

hval hpbi_xmlwriter_start_attribute(hval wv, hval namev) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w || !w->in_open_tag) RETB(false);
    hp_xw_close_attr(w);
    hstr *n = hp_std_as_str(namev);
    hbuf_putc(&w->out, ' ');
    hbuf_write(&w->out, n->data, n->len);
    hbuf_puts(&w->out, "=\"");
    w->in_attr = true;
    RETB(true);
}

hval hpbi_xmlwriter_start_attribute_ns(hval wv, hval prefv, hval namev, hval uriv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w || !w->in_open_tag) RETB(false);
    hp_xw_close_attr(w);
    const char *pref = prefv.tag == HV_NULL ? "" : hp_std_as_str(prefv)->data;
    const char *name = hp_std_as_str(namev)->data;
    const char *uri = uriv.tag == HV_NULL ? "" : hp_std_as_str(uriv)->data;
    if (*uri && *pref) {
        hbuf_printf(&w->out, " xmlns:%s=\"", pref);
        hp_xml_escape_into(&w->out, uri, strlen(uri), true);
        hbuf_putc(&w->out, '"');
    }
    if (*pref) hbuf_printf(&w->out, " %s:%s=\"", pref, name);
    else hbuf_printf(&w->out, " %s=\"", name);
    w->in_attr = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_attribute(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w || !w->in_attr) RETB(false);
    hp_xw_close_attr(w);
    RETB(true);
}

hval hpbi_xmlwriter_write_attribute(hval wv, hval namev, hval valv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_attribute(wv, namev))) RETB(false);
    hpbi_xmlwriter_text(wv, valv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_attribute(wv)));
}

hval hpbi_xmlwriter_write_attribute_ns(hval wv, hval prefv, hval namev, hval uriv, hval valv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_attribute_ns(wv, prefv, namev, uriv))) RETB(false);
    hpbi_xmlwriter_text(wv, valv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_attribute(wv)));
}

hval hpbi_xmlwriter_text(hval wv, hval contentv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hstr *c = hp_std_as_str(contentv);
    if (w->in_attr) { hp_xml_escape_into(&w->out, c->data, c->len, true); RETB(true); }
    if (w->in_comment || w->in_cdata || w->in_pi || w->in_dtd) {
        hbuf_write(&w->out, c->data, c->len);
        RETB(true);
    }
    hp_xw_close_open_tag(w);
    if (w->depth > 0) w->stack[w->depth - 1].has_text = true;
    hp_xml_escape_into(&w->out, c->data, c->len, false);
    RETB(true);
}

hval hpbi_xmlwriter_write_raw(hval wv, hval contentv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hp_xw_close_open_tag(w);
    hstr *c = hp_std_as_str(contentv);
    if (w->depth > 0) w->stack[w->depth - 1].has_text = true;
    hbuf_write(&w->out, c->data, c->len);
    RETB(true);
}

hval hpbi_xmlwriter_start_comment(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hp_xw_close_open_tag(w);
    if (w->indent && w->out.len > 0) hp_xw_indent(w, w->depth);
    hbuf_puts(&w->out, "<!--");
    w->in_comment = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_comment(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w || !w->in_comment) RETB(false);
    hbuf_puts(&w->out, "-->");
    w->in_comment = false;
    RETB(true);
}

hval hpbi_xmlwriter_write_comment(hval wv, hval contentv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_comment(wv))) RETB(false);
    hpbi_xmlwriter_text(wv, contentv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_comment(wv)));
}

hval hpbi_xmlwriter_start_cdata(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hp_xw_close_open_tag(w);
    if (w->depth > 0) w->stack[w->depth - 1].has_text = true;
    hbuf_puts(&w->out, "<![CDATA[");
    w->in_cdata = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_cdata(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w || !w->in_cdata) RETB(false);
    hbuf_puts(&w->out, "]]>");
    w->in_cdata = false;
    RETB(true);
}

hval hpbi_xmlwriter_write_cdata(hval wv, hval contentv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_cdata(wv))) RETB(false);
    hpbi_xmlwriter_text(wv, contentv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_cdata(wv)));
}

hval hpbi_xmlwriter_start_pi(hval wv, hval targetv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hp_xw_close_open_tag(w);
    hbuf_printf(&w->out, "<?%s ", hp_std_as_str(targetv)->data);
    w->in_pi = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_pi(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w || !w->in_pi) RETB(false);
    hbuf_puts(&w->out, "?>");
    w->in_pi = false;
    RETB(true);
}

hval hpbi_xmlwriter_write_pi(hval wv, hval targetv, hval contentv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_pi(wv, targetv))) RETB(false);
    hpbi_xmlwriter_text(wv, contentv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_pi(wv)));
}

hval hpbi_xmlwriter_start_dtd(hval wv, hval qnamev, hval pubv, hval sysv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hp_xw_close_open_tag(w);
    hbuf_printf(&w->out, "<!DOCTYPE %s", hp_std_as_str(qnamev)->data);
    if (pubv.tag != HV_NULL && hp_std_as_str(pubv)->len > 0)
        hbuf_printf(&w->out, " PUBLIC \"%s\"", hp_std_as_str(pubv)->data);
    if (sysv.tag != HV_NULL && hp_std_as_str(sysv)->len > 0) {
        if (pubv.tag == HV_NULL || hp_std_as_str(pubv)->len == 0) hbuf_puts(&w->out, " SYSTEM");
        hbuf_printf(&w->out, " \"%s\"", hp_std_as_str(sysv)->data);
    }
    hbuf_puts(&w->out, " [");
    w->in_dtd = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_dtd(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w || !w->in_dtd) RETB(false);
    hbuf_puts(&w->out, "]>\n");
    w->in_dtd = false;
    RETB(true);
}

hval hpbi_xmlwriter_write_dtd(hval wv, hval namev, hval pubv, hval sysv, hval contv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hp_xw_close_open_tag(w);
    hbuf_printf(&w->out, "<!DOCTYPE %s", hp_std_as_str(namev)->data);
    if (pubv.tag != HV_NULL && hp_std_as_str(pubv)->len > 0)
        hbuf_printf(&w->out, " PUBLIC \"%s\"", hp_std_as_str(pubv)->data);
    if (sysv.tag != HV_NULL && hp_std_as_str(sysv)->len > 0) {
        if (pubv.tag == HV_NULL || hp_std_as_str(pubv)->len == 0) hbuf_puts(&w->out, " SYSTEM");
        hbuf_printf(&w->out, " \"%s\"", hp_std_as_str(sysv)->data);
    }
    if (contv.tag != HV_NULL && hp_std_as_str(contv)->len > 0)
        hbuf_printf(&w->out, " [%s]", hp_std_as_str(contv)->data);
    hbuf_puts(&w->out, ">\n");
    RETB(true);
}

hval hpbi_xmlwriter_start_dtd_element(hval wv, hval qnamev) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hbuf_printf(&w->out, "<!ELEMENT %s ", hp_std_as_str(qnamev)->data);
    w->in_dtd_sub = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_dtd_element(hval wv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hbuf_putc(&w->out, '>');
    w->in_dtd_sub = false;
    RETB(true);
}

hval hpbi_xmlwriter_write_dtd_element(hval wv, hval namev, hval contv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_dtd_element(wv, namev))) RETB(false);
    hpbi_xmlwriter_write_raw(wv, contv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_dtd_element(wv)));
}

hval hpbi_xmlwriter_start_dtd_attlist(hval wv, hval namev) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    hbuf_printf(&w->out, "<!ATTLIST %s ", hp_std_as_str(namev)->data);
    w->in_dtd_sub = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_dtd_attlist(hval wv) {
    return hpbi_xmlwriter_end_dtd_element(wv);
}

hval hpbi_xmlwriter_write_dtd_attlist(hval wv, hval namev, hval contv) {
    if (!hp_val_to_bool(hpbi_xmlwriter_start_dtd_attlist(wv, namev))) RETB(false);
    hpbi_xmlwriter_write_raw(wv, contv);
    RETB(hp_val_to_bool(hpbi_xmlwriter_end_dtd_attlist(wv)));
}

hval hpbi_xmlwriter_start_dtd_entity(hval wv, hval namev, hval is_paramv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    bool is_p = hp_val_to_bool(is_paramv);
    hbuf_printf(&w->out, "<!ENTITY %s%s ", is_p ? "% " : "", hp_std_as_str(namev)->data);
    w->in_dtd_sub = true;
    RETB(true);
}

hval hpbi_xmlwriter_end_dtd_entity(hval wv) {
    return hpbi_xmlwriter_end_dtd_element(wv);
}

hval hpbi_xmlwriter_write_dtd_entity(hval wv, hval namev, hval contv, hval is_paramv,
                                     hval pubv, hval sysv, hval ndatav) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    bool is_p = is_paramv.tag != HV_NULL && hp_val_to_bool(is_paramv);
    hbuf_printf(&w->out, "<!ENTITY %s%s", is_p ? "% " : "", hp_std_as_str(namev)->data);
    if (pubv.tag != HV_NULL && hp_std_as_str(pubv)->len > 0)
        hbuf_printf(&w->out, " PUBLIC \"%s\"", hp_std_as_str(pubv)->data);
    if (sysv.tag != HV_NULL && hp_std_as_str(sysv)->len > 0) {
        if (pubv.tag == HV_NULL || hp_std_as_str(pubv)->len == 0) hbuf_puts(&w->out, " SYSTEM");
        hbuf_printf(&w->out, " \"%s\"", hp_std_as_str(sysv)->data);
    } else if (contv.tag != HV_NULL) {
        hbuf_printf(&w->out, " \"%s\"", hp_std_as_str(contv)->data);
    }
    if (ndatav.tag != HV_NULL && hp_std_as_str(ndatav)->len > 0)
        hbuf_printf(&w->out, " NDATA %s", hp_std_as_str(ndatav)->data);
    hbuf_putc(&w->out, '>');
    RETB(true);
}

hval hpbi_xmlwriter_output_memory(hval wv, hval flushv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETB(false);
    bool flush = flushv.tag == HV_NULL ? true : hp_val_to_bool(flushv);
    hstr *r = hp_str_new(w->out.data ? w->out.data : "", w->out.len);
    if (flush) { w->out.len = 0; if (w->out.data) w->out.data[0] = 0; }
    RETS(r);
}

hval hpbi_xmlwriter_flush(hval wv, hval emptyv) {
    HpXmlWriter *w = hp_xw_get(wv); if (!w) RETI(0);
    bool empty = emptyv.tag == HV_NULL ? true : hp_val_to_bool(emptyv);
    if (w->fp) {
        size_t n = w->out.len;
        if (n > 0) fwrite(w->out.data, 1, n, w->fp);
        fflush(w->fp);
        if (empty) { w->out.len = 0; if (w->out.data) w->out.data[0] = 0; }
        RETI((int64_t)n);
    }
    hval s = hpbi_xmlwriter_output_memory(wv, hp_of_bool(empty));
    return s;
}

/* =====================================================================
 * 4. SimpleXML (3/3) + dom_import_simplexml (1)
 * ===================================================================== */

typedef struct {
    const char *s;
    size_t len;
    size_t pos;
    int line;
    int col;
    bool err;
    char errmsg[128];
} HpSxmlCur;

static void hp_sxml_skip_ws(HpSxmlCur *c) {
    while (c->pos < c->len && hp_xml_is_ws(c->s[c->pos])) {
        if (c->s[c->pos] == '\n') { c->line++; c->col = 1; } else c->col++;
        c->pos++;
    }
}

static hval hp_sxml_parse_node(HpSxmlCur *c, int depth) {
    if (depth > 128) { c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "XML nesting too deep"); return hp_null; }
    hp_sxml_skip_ws(c);
    while (c->pos + 1 < c->len && c->s[c->pos] == '<' &&
           (c->s[c->pos + 1] == '?' || c->s[c->pos + 1] == '!')) {
        if (c->pos + 4 <= c->len && memcmp(c->s + c->pos, "<!--", 4) == 0) {
            const char *e = NULL;
            for (size_t k = c->pos + 4; k + 3 <= c->len; k++) if (memcmp(c->s + k, "-->", 3) == 0) { e = c->s + k; break; }
            if (!e) { c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Unclosed comment"); return hp_null; }
            c->pos = (size_t)((e + 3) - c->s);
        } else {
            size_t k = c->pos + 2;
            int bd = 0; char q = 0;
            while (k < c->len) {
                char ch = c->s[k];
                if (q) { if (ch == q) q = 0; }
                else if (ch == '"' || ch == '\'') q = ch;
                else if (ch == '[') bd++;
                else if (ch == ']') bd--;
                else if (ch == '>' && bd <= 0) break;
                k++;
            }
            if (k >= c->len) { c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Unclosed XML header"); return hp_null; }
            c->pos = k + 1;
        }
        hp_sxml_skip_ws(c);
    }
    if (c->pos >= c->len || c->s[c->pos] != '<') {
        c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Expected '<'"); return hp_null;
    }
    c->pos++;
    if (c->pos >= c->len || !hp_xml_is_name_start((unsigned char)c->s[c->pos])) {
        c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Invalid element name"); return hp_null;
    }
    size_t ns = c->pos;
    while (c->pos < c->len && hp_xml_is_name_char((unsigned char)c->s[c->pos])) c->pos++;
    char tag[128];
    size_t tlen = c->pos - ns; if (tlen >= sizeof tag) tlen = sizeof tag - 1;
    memcpy(tag, c->s + ns, tlen); tag[tlen] = 0;

    harr *attrs = hp_arr_new();
    bool self_close = false;
    while (c->pos < c->len) {
        hp_sxml_skip_ws(c);
        if (c->pos >= c->len) { c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Unexpected EOF in tag"); hp_val_rc_dec(hp_of_arr(attrs)); return hp_null; }
        if (c->s[c->pos] == '>') { c->pos++; break; }
        if (c->s[c->pos] == '/' && c->pos + 1 < c->len && c->s[c->pos + 1] == '>') {
            self_close = true; c->pos += 2; break;
        }
        size_t ks = c->pos;
        while (c->pos < c->len && c->s[c->pos] != '=' && !hp_xml_is_ws(c->s[c->pos])) c->pos++;
        size_t ke = c->pos;
        hp_sxml_skip_ws(c);
        if (c->pos >= c->len || c->s[c->pos] != '=') {
            c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Expected '=' in attribute"); hp_val_rc_dec(hp_of_arr(attrs)); return hp_null;
        }
        c->pos++;
        hp_sxml_skip_ws(c);
        if (c->pos >= c->len || (c->s[c->pos] != '"' && c->s[c->pos] != '\'')) {
            c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Expected quoted attribute"); hp_val_rc_dec(hp_of_arr(attrs)); return hp_null;
        }
        char q = c->s[c->pos++];
        size_t vs = c->pos;
        while (c->pos < c->len && c->s[c->pos] != q) c->pos++;
        if (c->pos >= c->len) {
            c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Unclosed attribute"); hp_val_rc_dec(hp_of_arr(attrs)); return hp_null;
        }
        size_t ve = c->pos++;
        size_t uvl = 0;
        char *uv = hp_xml_unescape(c->s + vs, ve - vs, &uvl);
        hp_arr_set_take(attrs, hp_of_str(hp_str_new(c->s + ks, ke - ks)), hp_of_str(hp_str_new(uv, uvl)));
        free(uv);
    }

    Buf text; buf_init(&text);
    harr *children = hp_arr_new();
    harr *node = hp_arr_new();
    hp_arr_set_take(node, hp_of_str(hp_str_lit("@tag")), hp_of_str(hp_str_cstr(tag)));
    hp_arr_set_take(node, hp_of_str(hp_str_lit("@attributes")), hp_of_arr(attrs));

    bool closed = self_close;
    if (!self_close) {
        while (c->pos < c->len) {
            if (c->s[c->pos] != '<') {
                size_t ts = c->pos;
                while (c->pos < c->len && c->s[c->pos] != '<') c->pos++;
                size_t ulen = 0;
                char *un = hp_xml_unescape(c->s + ts, c->pos - ts, &ulen);
                hbuf_write(&text, un, ulen);
                free(un);
                continue;
            }
            if (c->pos + 4 <= c->len && memcmp(c->s + c->pos, "<!--", 4) == 0) {
                const char *e = NULL;
                for (size_t k = c->pos + 4; k + 3 <= c->len; k++) if (memcmp(c->s + k, "-->", 3) == 0) { e = c->s + k; break; }
                if (!e) { c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Unclosed comment"); break; }
                c->pos = (size_t)((e + 3) - c->s);
                continue;
            }
            if (c->pos + 9 <= c->len && memcmp(c->s + c->pos, "<![CDATA[", 9) == 0) {
                const char *e = NULL;
                for (size_t k = c->pos + 9; k + 3 <= c->len; k++) if (memcmp(c->s + k, "]]>", 3) == 0) { e = c->s + k; break; }
                if (!e) { c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Unclosed CDATA"); break; }
                hbuf_write(&text, c->s + c->pos + 9, (size_t)(e - (c->s + c->pos + 9)));
                c->pos = (size_t)((e + 3) - c->s);
                continue;
            }
            if (c->pos + 1 < c->len && c->s[c->pos + 1] == '/') {
                c->pos += 2;
                hp_sxml_skip_ws(c);
                size_t es = c->pos;
                while (c->pos < c->len && hp_xml_is_name_char((unsigned char)c->s[c->pos])) c->pos++;
                size_t el = c->pos - es;
                hp_sxml_skip_ws(c);
                if (c->pos >= c->len || c->s[c->pos] != '>' || el != strlen(tag) || memcmp(c->s + es, tag, el) != 0) {
                    c->err = true; snprintf(c->errmsg, sizeof c->errmsg, "Mismatched closing tag");
                    break;
                }
                c->pos++;
                closed = true;
                break;
            }
            hval child = hp_sxml_parse_node(c, depth + 1);
            if (c->err) break;
            hp_val_rc_inc(child);
            hp_arr_push_take(children, child);
            hval ctag = hp_arr_get(child.u.a, hp_of_str(hp_str_lit("@tag")));
            if (ctag.tag == HV_STR) {
                hval existing = hp_arr_get(node, ctag);
                if (existing.tag == HV_NULL) {
                    hp_arr_set_take(node, hp_of_str(hp_str_copy(ctag.u.s)), child);
                } else if (existing.tag == HV_ARR && !existing.u.a->is_map) {
                    hp_arr_push_take(existing.u.a, child);
                } else {
                    harr *list = hp_arr_new();
                    hp_val_rc_inc(existing);
                    hp_arr_push_take(list, existing);
                    hp_arr_push_take(list, child);
                    hp_arr_set_take(node, hp_of_str(hp_str_copy(ctag.u.s)), hp_of_arr(list));
                }
            } else {
                hp_val_rc_dec(child);
            }
        }
    }
    if (!closed && !c->err) {
        c->err = true;
        snprintf(c->errmsg, sizeof c->errmsg, "Unclosed element <%s>", tag);
    }
    if (c->err) {
        buf_free(&text);
        hp_val_rc_dec(hp_of_arr(children));
        hp_val_rc_dec(hp_of_arr(node));
        return hp_null;
    }
    /* Trim whitespace-only text when element has children */
    size_t tl = text.len;
    if (children->len > 0 && hp_xml_is_all_ws(text.data ? text.data : "", tl)) tl = 0;
    hp_arr_set_take(node, hp_of_str(hp_str_lit("@text")), hp_of_str(hp_str_new(text.data ? text.data : "", tl)));
    hp_arr_set_take(node, hp_of_str(hp_str_lit("@children")), hp_of_arr(children));
    buf_free(&text);
    return hp_of_arr(node);
}

hval hpbi_simplexml_load_string(hval datav, hval clsv, hval optv, hval nsv, hval is_prefv) {
    (void)clsv; (void)optv; (void)nsv; (void)is_prefv;
    hstr *d = hp_std_as_str(datav);
    HpSxmlCur cur = { d->data, d->len, 0, 1, 1, false, "" };
    hval node = hp_sxml_parse_node(&cur, 0);
    if (cur.err || node.tag != HV_ARR) {
        hp_libxml_push_err(3, 4, cur.line, cur.col, "", cur.errmsg[0] ? cur.errmsg : "XML parse error");
        RETB(false);
    }
    return node;
}

hval hpbi_simplexml_load_file(hval pathv, hval clsv, hval optv, hval nsv, hval is_prefv) {
    hstr *p = hp_std_as_str(pathv);
    FILE *f = fopen(p->data, "rb");
    if (!f) {
        hp_libxml_push_err(3, 1, 0, 0, p->data, "Failed to open XML file");
        RETB(false);
    }
    Buf b; buf_init(&b);
    char tmp[4096];
    size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) hbuf_write(&b, tmp, n);
    fclose(f);
    hval s = hp_of_str(hp_str_new(b.data ? b.data : "", b.len));
    buf_free(&b);
    hval r = hpbi_simplexml_load_string(s, clsv, optv, nsv, is_prefv);
    hp_val_rc_dec(s);
    return r;
}

hval hpbi_dom_import_simplexml(hval nodev) {
    if (nodev.tag != HV_ARR) RETB(false);
    harr *src = nodev.u.a;
    harr *dom = hp_arr_new();
    hval tag = hp_arr_get(src, hp_of_str(hp_str_lit("@tag")));
    hval attrs = hp_arr_get(src, hp_of_str(hp_str_lit("@attributes")));
    hval text = hp_arr_get(src, hp_of_str(hp_str_lit("@text")));
    hval children = hp_arr_get(src, hp_of_str(hp_str_lit("@children")));
    hp_val_rc_inc(tag);
    hp_arr_set_take(dom, hp_of_str(hp_str_lit("nodeName")), tag.tag == HV_STR ? tag : hp_of_str(hp_str_lit("")));
    hp_arr_set_take(dom, hp_of_str(hp_str_lit("nodeType")), hp_of_int(1));
    hp_val_rc_inc(text);
    hp_arr_set_take(dom, hp_of_str(hp_str_lit("nodeValue")), text.tag == HV_STR ? text : hp_of_str(hp_str_lit("")));
    if (attrs.tag == HV_ARR) { hp_val_rc_inc(attrs); hp_arr_set_take(dom, hp_of_str(hp_str_lit("attributes")), attrs); }
    else hp_arr_set_take(dom, hp_of_str(hp_str_lit("attributes")), hp_of_arr(hp_arr_new()));
    harr *dch = hp_arr_new();
    if (children.tag == HV_ARR) {
        for (size_t i = 0; i < children.u.a->len; i++) {
            hp_arr_push_take(dch, hpbi_dom_import_simplexml(children.u.a->vals[i]));
        }
    }
    hp_arr_set_take(dom, hp_of_str(hp_str_lit("childNodes")), hp_of_arr(dch));
    return hp_of_arr(dom);
}

hval hpbi_simplexml_import_dom(hval nodev, hval clsv) {
    (void)clsv;
    if (nodev.tag != HV_ARR) RETB(false);
    harr *src = nodev.u.a;
    hval nm = hp_arr_get(src, hp_of_str(hp_str_lit("nodeName")));
    if (nm.tag != HV_STR) return nodev; /* Already SimpleXML */
    harr *sx = hp_arr_new();
    hp_val_rc_inc(nm);
    hp_arr_set_take(sx, hp_of_str(hp_str_lit("@tag")), nm);
    hval attrs = hp_arr_get(src, hp_of_str(hp_str_lit("attributes")));
    if (attrs.tag == HV_ARR) { hp_val_rc_inc(attrs); hp_arr_set_take(sx, hp_of_str(hp_str_lit("@attributes")), attrs); }
    else hp_arr_set_take(sx, hp_of_str(hp_str_lit("@attributes")), hp_of_arr(hp_arr_new()));
    hval nv = hp_arr_get(src, hp_of_str(hp_str_lit("nodeValue")));
    if (nv.tag == HV_STR) { hp_val_rc_inc(nv); hp_arr_set_take(sx, hp_of_str(hp_str_lit("@text")), nv); }
    else hp_arr_set_take(sx, hp_of_str(hp_str_lit("@text")), hp_of_str(hp_str_lit("")));
    harr *sch = hp_arr_new();
    hval ch = hp_arr_get(src, hp_of_str(hp_str_lit("childNodes")));
    if (ch.tag == HV_ARR) {
        for (size_t i = 0; i < ch.u.a->len; i++) {
            hval c = hpbi_simplexml_import_dom(ch.u.a->vals[i], hp_null);
            if (c.tag == HV_ARR) {
                hp_val_rc_inc(c);
                hp_arr_push_take(sch, c);
                hval ctag = hp_arr_get(c.u.a, hp_of_str(hp_str_lit("@tag")));
                if (ctag.tag == HV_STR) {
                    hval existing = hp_arr_get(sx, ctag);
                    if (existing.tag == HV_NULL) {
                        hp_arr_set_take(sx, hp_of_str(hp_str_copy(ctag.u.s)), c);
                    } else if (existing.tag == HV_ARR && !existing.u.a->is_map) {
                        hp_arr_push_take(existing.u.a, c);
                    } else {
                        harr *list = hp_arr_new();
                        hp_val_rc_inc(existing);
                        hp_arr_push_take(list, existing);
                        hp_arr_push_take(list, c);
                        hp_arr_set_take(sx, hp_of_str(hp_str_copy(ctag.u.s)), hp_of_arr(list));
                    }
                } else hp_val_rc_dec(c);
            }
        }
    }
    hp_arr_set_take(sx, hp_of_str(hp_str_lit("@children")), hp_of_arr(sch));
    return hp_of_arr(sx);
}

/* =====================================================================
 * 5. fileinfo (6/6) — Pure C11 magic-byte MIME detector
 * ===================================================================== */

#define HP_FINFO_MAX 32
typedef struct {
    bool used;
    int flags;
} HpFinfo;

static HpFinfo g_finfos[HP_FINFO_MAX];

static const char *hp_detect_mime_bytes(const unsigned char *d, size_t n, const char **out_enc) {
    if (out_enc) *out_enc = "binary";
    if (n == 0) { if (out_enc) *out_enc = "binary"; return "application/x-empty"; }
    /* Images */
    if (n >= 8 && memcmp(d, "\x89PNG\r\n\x1a\n", 8) == 0) return "image/png";
    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return "image/jpeg";
    if (n >= 6 && (memcmp(d, "GIF87a", 6) == 0 || memcmp(d, "GIF89a", 6) == 0)) return "image/gif";
    if (n >= 12 && memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WEBP", 4) == 0) return "image/webp";
    if (n >= 2 && d[0] == 'B' && d[1] == 'M') return "image/bmp";
    if (n >= 4 && d[0] == 0 && d[1] == 0 && d[2] == 1 && d[3] == 0) return "image/x-icon";
    if (n >= 4 && ((d[0] == 'I' && d[1] == 'I' && d[2] == 42 && d[3] == 0) ||
                   (d[0] == 'M' && d[1] == 'M' && d[2] == 0 && d[3] == 42))) return "image/tiff";
    /* Documents & archives */
    if (n >= 5 && memcmp(d, "%PDF-", 5) == 0) return "application/pdf";
    if (n >= 4 && d[0] == 'P' && d[1] == 'K' && (d[2] == 3 || d[2] == 5 || d[2] == 7) && (d[3] == 4 || d[3] == 6 || d[3] == 8))
        return "application/zip";
    if (n >= 2 && d[0] == 0x1F && d[1] == 0x8B) return "application/gzip";
    if (n >= 3 && memcmp(d, "BZh", 3) == 0) return "application/x-bzip2";
    if (n >= 6 && memcmp(d, "\xFD" "7zXZ\x00", 6) == 0) return "application/x-xz";
    if (n >= 4 && d[0] == 0x28 && d[1] == 0xB5 && d[2] == 0x2F && d[3] == 0xFD) return "application/zstd";
    if (n >= 6 && memcmp(d, "7z\xBC\xAF\x27\x1C", 6) == 0) return "application/x-7z-compressed";
    if (n >= 262 && memcmp(d + 257, "ustar", 5) == 0) return "application/x-tar";
    /* Binaries & DB */
    if (n >= 4 && d[0] == 0x7F && d[1] == 'E' && d[2] == 'L' && d[3] == 'F') return "application/x-elf";
    if (n >= 2 && d[0] == 'M' && d[1] == 'Z') return "application/vnd.microsoft.portable-executable";
    if (n >= 4 && ((d[0] == 0xFE && d[1] == 0xED && d[2] == 0xFA && (d[3] == 0xCE || d[3] == 0xCF)) ||
                   (d[0] == 0xCF && d[1] == 0xFA && d[2] == 0xED && d[3] == 0xFE) ||
                   (d[0] == 0xCE && d[1] == 0xFA && d[2] == 0xED && d[3] == 0xFE))) return "application/x-mach-binary";
    if (n >= 4 && d[0] == 0x00 && d[1] == 0x61 && d[2] == 0x73 && d[3] == 0x6D) return "application/wasm";
    if (n >= 16 && memcmp(d, "SQLite format 3\0", 16) == 0) return "application/x-sqlite3";
    /* Audio & Video */
    if (n >= 3 && memcmp(d, "ID3", 3) == 0) return "audio/mpeg";
    if (n >= 2 && d[0] == 0xFF && (d[1] & 0xE0) == 0xE0) return "audio/mpeg";
    if (n >= 4 && memcmp(d, "OggS", 4) == 0) return "application/ogg";
    if (n >= 4 && memcmp(d, "fLaC", 4) == 0) return "audio/flac";
    if (n >= 12 && memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WAVE", 4) == 0) return "audio/x-wav";
    if (n >= 8 && memcmp(d + 4, "ftyp", 4) == 0) return "video/mp4";
    if (n >= 4 && d[0] == 0x1A && d[1] == 0x45 && d[2] == 0xDF && d[3] == 0xA3) return "video/webm";

    /* Text checks */
    size_t i = 0;
    while (i < n && (d[i] == ' ' || d[i] == '\t' || d[i] == '\r' || d[i] == '\n')) i++;
    const char *s = (const char *)(d + i);
    size_t rem = n - i;
    bool is_text = true;
    bool non_ascii = false;
    size_t chk = n < 4096 ? n : 4096;
    for (size_t k = 0; k < chk; k++) {
        if (d[k] == 0) { is_text = false; break; }
        if (d[k] >= 0x80) non_ascii = true;
    }
    if (is_text) {
        if (out_enc) *out_enc = non_ascii ? "utf-8" : "us-ascii";
        if (rem >= 5 && (memcmp(s, "<?php", 5) == 0 || (rem >= 6 && memcmp(s, "<?hphp", 6) == 0)))
            return "text/x-php";
        if (rem >= 2 && s[0] == '#' && s[1] == '!') return "text/x-shellscript";
        if (rem >= 5 && strncasecmp(s, "<?xml", 5) == 0) {
            if (strstr(s, "<svg") != NULL) return "image/svg+xml";
            return "text/xml";
        }
        if (rem >= 4 && strncasecmp(s, "<svg", 4) == 0) return "image/svg+xml";
        if (rem >= 14 && strncasecmp(s, "<!doctype html", 14) == 0) return "text/html";
        if (rem >= 5 && strncasecmp(s, "<html", 5) == 0) return "text/html";
        if (rem >= 2 && (s[0] == '{' || s[0] == '[') &&
            (s[rem - 1] == '}' || s[rem - 1] == ']' || memchr(s, ':', rem) != NULL)) {
            if (s[0] == '{' && memchr(s, '"', rem) != NULL) return "application/json";
            if (s[0] == '[' && (s[1] == '{' || s[1] == '"' || s[1] == ']' || (s[1] >= '0' && s[1] <= '9')))
                return "application/json";
        }
        return "text/plain";
    }
    return "application/octet-stream";
}

static hval hp_finfo_format(const unsigned char *d, size_t n, int flags) {
    const char *enc = "binary";
    const char *mime = hp_detect_mime_bytes(d, n, &enc);
    if (flags == 1024) RETS(hp_str_cstr(enc)); /* FILEINFO_MIME_ENCODING */
    if (flags == 1040) { /* FILEINFO_MIME */
        char buf[128];
        snprintf(buf, sizeof buf, "%s; charset=%s", mime, enc);
        RETS(hp_str_cstr(buf));
    }
    RETS(hp_str_cstr(mime));
}

hval hpbi_finfo_open(hval flagsv, hval magicv) {
    (void)magicv;
    int flags = flagsv.tag == HV_NULL ? 0 : (int)hp_val_to_int(flagsv);
    for (int i = 1; i < HP_FINFO_MAX; i++) {
        if (!g_finfos[i].used) {
            g_finfos[i].used = true;
            g_finfos[i].flags = flags;
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_finfo_close(hval fv) {
    int64_t id = hp_val_to_int(fv);
    if (id <= 0 || id >= HP_FINFO_MAX || !g_finfos[id].used) RETB(false);
    g_finfos[id].used = false;
    RETB(true);
}

hval hpbi_finfo_set_flags(hval fv, hval flagsv) {
    int64_t id = hp_val_to_int(fv);
    if (id <= 0 || id >= HP_FINFO_MAX || !g_finfos[id].used) RETB(false);
    g_finfos[id].flags = (int)hp_val_to_int(flagsv);
    RETB(true);
}

hval hpbi_finfo_buffer(hval fv, hval bufv, hval flagsv, hval ctxv) {
    (void)ctxv;
    int64_t id = hp_val_to_int(fv);
    int flags = (id > 0 && id < HP_FINFO_MAX && g_finfos[id].used) ? g_finfos[id].flags : 0;
    if (flagsv.tag != HV_NULL) flags = (int)hp_val_to_int(flagsv);
    hstr *b = hp_std_as_str(bufv);
    return hp_finfo_format((const unsigned char *)b->data, b->len, flags);
}

hval hpbi_finfo_file(hval fv, hval pathv, hval flagsv, hval ctxv) {
    (void)ctxv;
    int64_t id = hp_val_to_int(fv);
    int flags = (id > 0 && id < HP_FINFO_MAX && g_finfos[id].used) ? g_finfos[id].flags : 0;
    if (flagsv.tag != HV_NULL) flags = (int)hp_val_to_int(flagsv);
    hstr *p = hp_std_as_str(pathv);
    FILE *fp = fopen(p->data, "rb");
    if (!fp) RETB(false);
    unsigned char sample[8192];
    size_t n = fread(sample, 1, sizeof sample, fp);
    fclose(fp);
    return hp_finfo_format(sample, n, flags);
}

hval hpbi_mime_content_type(hval pathv) {
    hstr *p = hp_std_as_str(pathv);
    FILE *fp = fopen(p->data, "rb");
    if (!fp) RETB(false);
    unsigned char sample[8192];
    size_t n = fread(sample, 1, sizeof sample, fp);
    fclose(fp);
    const char *enc = NULL;
    RETS(hp_str_cstr(hp_detect_mime_bytes(sample, n, &enc)));
}

/* =====================================================================
 * 6. tokenizer (2/2) — Pure C11 PHP/HolyPHP scanner
 * ===================================================================== */

typedef struct { int id; const char *name; } HpTokName;

static const HpTokName HP_TOK_NAMES[] = {
    { 317, "T_LNUMBER" }, { 318, "T_DNUMBER" }, { 319, "T_STRING" },
    { 320, "T_VARIABLE" }, { 321, "T_INLINE_HTML" }, { 323, "T_CONSTANT_ENCAPSED_STRING" },
    { 324, "T_STRING_VARNAME" }, { 330, "T_ARRAY" }, { 331, "T_AS" },
    { 334, "T_BREAK" }, { 336, "T_CASE" }, { 337, "T_CATCH" }, { 338, "T_CLASS" },
    { 340, "T_CONST" }, { 341, "T_CONTINUE" }, { 342, "T_DEFAULT" }, { 343, "T_DO" },
    { 344, "T_ECHO" }, { 345, "T_ELSE" }, { 346, "T_ELSEIF" }, { 348, "T_EXTENDS" },
    { 349, "T_FINALLY" }, { 350, "T_FN" }, { 351, "T_FOR" }, { 352, "T_FOREACH" },
    { 353, "T_FUNCTION" }, { 354, "T_GLOBAL" }, { 355, "T_IF" }, { 356, "T_IMPLEMENTS" },
    { 357, "T_INCLUDE" }, { 358, "T_INTERFACE" }, { 359, "T_MATCH" }, { 360, "T_NAMESPACE" },
    { 361, "T_NEW" }, { 362, "T_PRIVATE" }, { 363, "T_PROTECTED" }, { 364, "T_PUBLIC" },
    { 365, "T_REQUIRE" }, { 366, "T_RETURN" }, { 367, "T_STATIC" }, { 368, "T_SWITCH" },
    { 369, "T_THROW" }, { 370, "T_TRAIT" }, { 371, "T_TRY" }, { 372, "T_USE" },
    { 373, "T_WHILE" }, { 374, "T_YIELD" },
    { 375, "T_BOOLEAN_AND" }, { 376, "T_BOOLEAN_OR" }, { 377, "T_COALESCE" },
    { 378, "T_DEC" }, { 379, "T_DOUBLE_ARROW" }, { 380, "T_DOUBLE_COLON" },
    { 381, "T_INC" }, { 382, "T_IS_EQUAL" }, { 383, "T_IS_GREATER_OR_EQUAL" },
    { 384, "T_IS_IDENTICAL" }, { 385, "T_IS_NOT_EQUAL" }, { 386, "T_IS_NOT_IDENTICAL" },
    { 387, "T_COMMENT" }, { 388, "T_DOC_COMMENT" }, { 389, "T_OPEN_TAG" },
    { 390, "T_OPEN_TAG_WITH_ECHO" }, { 391, "T_CLOSE_TAG" }, { 392, "T_WHITESPACE" },
    { 393, "T_IS_SMALLER_OR_EQUAL" }, { 394, "T_OBJECT_OPERATOR" }, { 395, "T_SPACESHIP" },
    { 396, "T_CONCAT_EQUAL" }, { 397, "T_PLUS_EQUAL" }, { 398, "T_MINUS_EQUAL" },
    { 399, "T_POW" },
    { 0, NULL }
};

hval hpbi_token_name(hval idv) {
    int id = (int)hp_val_to_int(idv);
    for (int i = 0; HP_TOK_NAMES[i].name; i++) {
        if (HP_TOK_NAMES[i].id == id) RETS(hp_str_cstr(HP_TOK_NAMES[i].name));
    }
    RETS(hp_str_lit("UNKNOWN"));
}

static int hp_tok_keyword(const char *s, size_t len) {
    typedef struct { const char *kw; int id; } Kw;
    static const Kw kws[] = {
        { "array", 330 }, { "as", 331 }, { "break", 334 }, { "case", 336 },
        { "catch", 337 }, { "class", 338 }, { "const", 340 }, { "continue", 341 },
        { "default", 342 }, { "do", 343 }, { "echo", 344 }, { "else", 345 },
        { "elseif", 346 }, { "extends", 348 }, { "finally", 349 }, { "fn", 350 },
        { "for", 351 }, { "foreach", 352 }, { "function", 353 }, { "global", 354 },
        { "if", 355 }, { "implements", 356 }, { "include", 357 }, { "interface", 358 },
        { "match", 359 }, { "namespace", 360 }, { "new", 361 }, { "private", 362 },
        { "protected", 363 }, { "public", 364 }, { "require", 365 }, { "return", 366 },
        { "static", 367 }, { "switch", 368 }, { "throw", 369 }, { "trait", 370 },
        { "try", 371 }, { "use", 372 }, { "while", 373 }, { "yield", 374 },
        { NULL, 0 }
    };
    for (int i = 0; kws[i].kw; i++) {
        if (strlen(kws[i].kw) == len && strncasecmp(kws[i].kw, s, len) == 0) return kws[i].id;
    }
    return 319; /* T_STRING */
}

static void hp_tok_push(harr *out, int id, const char *s, size_t len, int line) {
    harr *t = hp_arr_new();
    hp_arr_push_take(t, hp_of_int(id));
    hp_arr_push_take(t, hp_of_str(hp_str_new(s, len)));
    hp_arr_push_take(t, hp_of_int(line));
    hp_arr_push_take(out, hp_of_arr(t));
}

hval hpbi_token_get_all(hval codev, hval flagsv) {
    (void)flagsv;
    hstr *src = hp_std_as_str(codev);
    const char *s = src->data;
    size_t n = src->len, i = 0;
    int line = 1;
    bool in_php = false;
    harr *out = hp_arr_new();

    while (i < n) {
        if (!in_php) {
            size_t st = i;
            int sl = line;
            while (i < n && !(s[i] == '<' && i + 1 < n && s[i + 1] == '?')) {
                if (s[i] == '\n') line++;
                i++;
            }
            if (i > st) hp_tok_push(out, 321, s + st, i - st, sl);
            if (i < n) {
                sl = line;
                if (i + 3 <= n && memcmp(s + i, "<?=", 3) == 0) {
                    hp_tok_push(out, 390, s + i, 3, sl); i += 3; in_php = true;
                } else if (i + 6 <= n && strncasecmp(s + i, "<?hphp", 6) == 0) {
                    size_t e = i + 6;
                    if (e < n && (s[e] == ' ' || s[e] == '\t' || s[e] == '\r' || s[e] == '\n')) {
                        if (s[e] == '\n') line++;
                        e++;
                    }
                    hp_tok_push(out, 389, s + i, e - i, sl); i = e; in_php = true;
                } else if (i + 5 <= n && strncasecmp(s + i, "<?php", 5) == 0) {
                    size_t e = i + 5;
                    if (e < n && (s[e] == ' ' || s[e] == '\t' || s[e] == '\r' || s[e] == '\n')) {
                        if (s[e] == '\n') line++;
                        e++;
                    }
                    hp_tok_push(out, 389, s + i, e - i, sl); i = e; in_php = true;
                } else {
                    hp_tok_push(out, 389, s + i, 2, sl); i += 2; in_php = true;
                }
            }
            continue;
        }
        char c = s[i];
        int sl = line;
        /* Close tag */
        if (c == '?' && i + 1 < n && s[i + 1] == '>') {
            hp_tok_push(out, 391, "?>", 2, sl); i += 2; in_php = false; continue;
        }
        /* Whitespace */
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            size_t st = i;
            while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) {
                if (s[i] == '\n') line++;
                i++;
            }
            hp_tok_push(out, 392, s + st, i - st, sl); continue;
        }
        /* Comments */
        if ((c == '/' && i + 1 < n && s[i + 1] == '/') || c == '#') {
            size_t st = i;
            while (i < n && s[i] != '\n') i++;
            hp_tok_push(out, 387, s + st, i - st, sl); continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            size_t st = i;
            bool is_doc = (i + 2 < n && s[i + 2] == '*');
            i += 2;
            while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) {
                if (s[i] == '\n') line++;
                i++;
            }
            if (i + 1 < n) i += 2;
            hp_tok_push(out, is_doc ? 388 : 387, s + st, i - st, sl); continue;
        }
        /* Variable */
        if (c == '$' && i + 1 < n && (isalpha((unsigned char)s[i + 1]) || s[i + 1] == '_')) {
            size_t st = i++;
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_')) i++;
            hp_tok_push(out, 320, s + st, i - st, sl); continue;
        }
        /* Strings */
        if (c == '\'' || c == '"') {
            char q = c;
            size_t st = i++;
            while (i < n) {
                if (s[i] == '\\' && i + 1 < n) { if (s[i + 1] == '\n') line++; i += 2; continue; }
                if (s[i] == '\n') line++;
                if (s[i] == q) { i++; break; }
                i++;
            }
            hp_tok_push(out, 323, s + st, i - st, sl); continue;
        }
        /* Numbers */
        if (isdigit((unsigned char)c)) {
            size_t st = i;
            bool flt = false;
            while (i < n && (isdigit((unsigned char)s[i]) || s[i] == '_' || s[i] == '.')) {
                if (s[i] == '.') flt = true;
                i++;
            }
            hp_tok_push(out, flt ? 318 : 317, s + st, i - st, sl); continue;
        }
        /* Identifiers / keywords */
        if (isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80) {
            size_t st = i;
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_' || (unsigned char)s[i] >= 0x80)) i++;
            int kid = hp_tok_keyword(s + st, i - st);
            hp_tok_push(out, kid, s + st, i - st, sl); continue;
        }
        /* Multi-char operators */
        if (i + 3 <= n) {
            if (memcmp(s + i, "===", 3) == 0) { hp_tok_push(out, 384, "===", 3, sl); i += 3; continue; }
            if (memcmp(s + i, "!==", 3) == 0) { hp_tok_push(out, 386, "!==", 3, sl); i += 3; continue; }
            if (memcmp(s + i, "<=>", 3) == 0) { hp_tok_push(out, 395, "<=>", 3, sl); i += 3; continue; }
        }
        if (i + 2 <= n) {
            const char *p2 = s + i;
            int id2 = 0;
            if (memcmp(p2, "==", 2) == 0) id2 = 382;
            else if (memcmp(p2, "!=", 2) == 0 || memcmp(p2, "<>", 2) == 0) id2 = 385;
            else if (memcmp(p2, "<=", 2) == 0) id2 = 393;
            else if (memcmp(p2, ">=", 2) == 0) id2 = 383;
            else if (memcmp(p2, "=>", 2) == 0) id2 = 379;
            else if (memcmp(p2, "->", 2) == 0) id2 = 394;
            else if (memcmp(p2, "::", 2) == 0) id2 = 380;
            else if (memcmp(p2, "??", 2) == 0) id2 = 377;
            else if (memcmp(p2, "&&", 2) == 0) id2 = 375;
            else if (memcmp(p2, "||", 2) == 0) id2 = 376;
            else if (memcmp(p2, "++", 2) == 0) id2 = 381;
            else if (memcmp(p2, "--", 2) == 0) id2 = 378;
            else if (memcmp(p2, ".=", 2) == 0) id2 = 396;
            else if (memcmp(p2, "+=", 2) == 0) id2 = 397;
            else if (memcmp(p2, "-=", 2) == 0) id2 = 398;
            else if (memcmp(p2, "**", 2) == 0) id2 = 399;
            if (id2) { hp_tok_push(out, id2, p2, 2, sl); i += 2; continue; }
        }
        hp_arr_push_take(out, hp_of_str(hp_str_new(s + i, 1)));
        i++;
    }
    return hp_of_arr(out);
}

/* =====================================================================
 * 7. session (23/23) — File-backed PHP session manager
 * ===================================================================== */

static _Thread_local int g_sess_status = 1; /* 1=NONE, 2=ACTIVE */
static _Thread_local char g_sess_name[64] = "PHPSESSID";
static _Thread_local char g_sess_module[32] = "files";
static _Thread_local char g_sess_save_path[256] = "/tmp";
static _Thread_local char g_sess_id[128] = "";
static _Thread_local char g_sess_cache_limiter[32] = "nocache";
static _Thread_local int g_sess_cache_expire = 180;
static _Thread_local int64_t g_sess_ck_life = 0;
static _Thread_local char g_sess_ck_path[128] = "/";
static _Thread_local char g_sess_ck_domain[128] = "";
static _Thread_local bool g_sess_ck_secure = false;
static _Thread_local bool g_sess_ck_httponly = false;
static _Thread_local char g_sess_ck_samesite[32] = "";
static _Thread_local char g_sess_snapshot[4096] = "";
static _Thread_local harr *g_sess_data = NULL;
static _Thread_local hval g_sess_h_open = { .tag = HV_NULL };
static _Thread_local hval g_sess_h_close = { .tag = HV_NULL };
static _Thread_local hval g_sess_h_read = { .tag = HV_NULL };
static _Thread_local hval g_sess_h_write = { .tag = HV_NULL };
static _Thread_local hval g_sess_h_destroy = { .tag = HV_NULL };
static _Thread_local hval g_sess_h_gc = { .tag = HV_NULL };

static void hp_sess_ensure_data(void) {
    if (!g_sess_data) g_sess_data = hp_arr_new();
}

static void hp_sess_file_path(const char *id, char *out, size_t cap) {
    snprintf(out, cap, "%s/sess_%s", g_sess_save_path, id);
}

static void hp_sess_gen_id(const char *prefix, char *out, size_t cap) {
    unsigned char rnd[16];
    hval rv = hpbi_random_bytes(hp_of_int(16));
    if (rv.tag == HV_STR && rv.u.s->len >= 16) memcpy(rnd, rv.u.s->data, 16);
    else for (int i = 0; i < 16; i++) rnd[i] = (unsigned char)((rand() ^ i) & 0xFF);
    hp_val_rc_dec(rv);
    static const char hx[] = "0123456789abcdef";
    char hex[33];
    for (int i = 0; i < 16; i++) { hex[i * 2] = hx[rnd[i] >> 4]; hex[i * 2 + 1] = hx[rnd[i] & 0xF]; }
    hex[32] = 0;
    snprintf(out, cap, "%s%s", prefix ? prefix : "", hex);
}

hval hpbi_session_name(hval namev) {
    char prev[64]; snprintf(prev, sizeof prev, "%s", g_sess_name);
    if (namev.tag != HV_NULL) snprintf(g_sess_name, sizeof g_sess_name, "%s", hp_std_as_str(namev)->data);
    RETS(hp_str_cstr(prev));
}

hval hpbi_session_module_name(hval modv) {
    char prev[32]; snprintf(prev, sizeof prev, "%s", g_sess_module);
    if (modv.tag != HV_NULL) snprintf(g_sess_module, sizeof g_sess_module, "%s", hp_std_as_str(modv)->data);
    RETS(hp_str_cstr(prev));
}

hval hpbi_session_save_path(hval pathv) {
    char prev[256]; snprintf(prev, sizeof prev, "%s", g_sess_save_path);
    if (pathv.tag != HV_NULL) snprintf(g_sess_save_path, sizeof g_sess_save_path, "%s", hp_std_as_str(pathv)->data);
    RETS(hp_str_cstr(prev));
}

hval hpbi_session_id(hval idv) {
    char prev[128]; snprintf(prev, sizeof prev, "%s", g_sess_id);
    if (idv.tag != HV_NULL) snprintf(g_sess_id, sizeof g_sess_id, "%s", hp_std_as_str(idv)->data);
    RETS(hp_str_cstr(prev));
}

hval hpbi_session_create_id(hval prefv) {
    const char *pref = prefv.tag == HV_NULL ? "" : hp_std_as_str(prefv)->data;
    char id[128];
    hp_sess_gen_id(pref, id, sizeof id);
    RETS(hp_str_cstr(id));
}

hval hpbi_session_status(void) { RETI(g_sess_status); }

hval hpbi_session_cache_limiter(hval valv) {
    char prev[32]; snprintf(prev, sizeof prev, "%s", g_sess_cache_limiter);
    if (valv.tag != HV_NULL) snprintf(g_sess_cache_limiter, sizeof g_sess_cache_limiter, "%s", hp_std_as_str(valv)->data);
    RETS(hp_str_cstr(prev));
}

hval hpbi_session_cache_expire(hval valv) {
    int prev = g_sess_cache_expire;
    if (valv.tag != HV_NULL) g_sess_cache_expire = (int)hp_val_to_int(valv);
    RETI(prev);
}

hval hpbi_session_get_cookie_params(void) {
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("lifetime")), hp_of_int(g_sess_ck_life));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("path")), hp_of_str(hp_str_cstr(g_sess_ck_path)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("domain")), hp_of_str(hp_str_cstr(g_sess_ck_domain)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("secure")), hp_of_bool(g_sess_ck_secure));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("httponly")), hp_of_bool(g_sess_ck_httponly));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("samesite")), hp_of_str(hp_str_cstr(g_sess_ck_samesite)));
    return hp_of_arr(m);
}

hval hpbi_session_set_cookie_params(hval lifev, hval pathv, hval domv, hval secv, hval httpv) {
    if (lifev.tag == HV_ARR) {
        harr *m = lifev.u.a;
        hval v;
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("lifetime")))).tag != HV_NULL) g_sess_ck_life = hp_val_to_int(v);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("path")))).tag != HV_NULL) snprintf(g_sess_ck_path, sizeof g_sess_ck_path, "%s", hp_std_as_str(v)->data);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("domain")))).tag != HV_NULL) snprintf(g_sess_ck_domain, sizeof g_sess_ck_domain, "%s", hp_std_as_str(v)->data);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("secure")))).tag != HV_NULL) g_sess_ck_secure = hp_val_to_bool(v);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("httponly")))).tag != HV_NULL) g_sess_ck_httponly = hp_val_to_bool(v);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("samesite")))).tag != HV_NULL) snprintf(g_sess_ck_samesite, sizeof g_sess_ck_samesite, "%s", hp_std_as_str(v)->data);
        RETB(true);
    }
    g_sess_ck_life = hp_val_to_int(lifev);
    if (pathv.tag != HV_NULL) snprintf(g_sess_ck_path, sizeof g_sess_ck_path, "%s", hp_std_as_str(pathv)->data);
    if (domv.tag != HV_NULL) snprintf(g_sess_ck_domain, sizeof g_sess_ck_domain, "%s", hp_std_as_str(domv)->data);
    if (secv.tag != HV_NULL) g_sess_ck_secure = hp_val_to_bool(secv);
    if (httpv.tag != HV_NULL) g_sess_ck_httponly = hp_val_to_bool(httpv);
    RETB(true);
}

hval hpbi_session_encode(void) {
    hp_sess_ensure_data();
    hval sv = hpbi_serialize(hp_of_arr(g_sess_data));
    return sv;
}

hval hpbi_session_decode(hval datav) {
    hp_sess_ensure_data();
    hstr *d = hp_std_as_str(datav);
    if (d->len == 0) { RETB(true); }
    hval uv = hpbi_unserialize(datav);
    if (uv.tag == HV_ARR) {
        if (g_sess_data) hp_val_rc_dec(hp_of_arr(g_sess_data));
        g_sess_data = uv.u.a;
        RETB(true);
    }
    hp_val_rc_dec(uv);
    RETB(false);
}

hval hpbi_session_start(hval optsv) {
    if (optsv.tag == HV_ARR) {
        hval sp = hp_arr_get(optsv.u.a, hp_of_str(hp_str_lit("save_path")));
        if (sp.tag == HV_STR) snprintf(g_sess_save_path, sizeof g_sess_save_path, "%s", sp.u.s->data);
        hval nm = hp_arr_get(optsv.u.a, hp_of_str(hp_str_lit("name")));
        if (nm.tag == HV_STR) snprintf(g_sess_name, sizeof g_sess_name, "%s", nm.u.s->data);
    }
    if (!g_sess_id[0]) hp_sess_gen_id("", g_sess_id, sizeof g_sess_id);
    hp_sess_ensure_data();
    char raw[4096] = "";
    if (g_sess_h_read.tag == HV_CLO) {
        hval idv = hp_of_str(hp_str_cstr(g_sess_id));
        hp_val_rc_inc(idv);
        hval args[1] = { idv };
        hval rv = hp_closure_call(g_sess_h_read.u.p, 1, args);
        if (rv.tag == HV_STR) snprintf(raw, sizeof raw, "%.*s", (int)rv.u.s->len, rv.u.s->data);
        hp_val_rc_dec(rv); hp_val_rc_dec(idv);
    } else {
        char fp[512];
        hp_sess_file_path(g_sess_id, fp, sizeof fp);
        FILE *f = fopen(fp, "rb");
        if (f) {
            size_t got = fread(raw, 1, sizeof raw - 1, f);
            raw[got] = 0;
            fclose(f);
        }
    }
    snprintf(g_sess_snapshot, sizeof g_sess_snapshot, "%s", raw);
    if (raw[0]) {
        hval rv = hp_of_str(hp_str_cstr(raw));
        hpbi_session_decode(rv);
        hp_val_rc_dec(rv);
    }
    g_sess_status = 2;
    RETB(true);
}

hval hpbi_session_write_close(void) {
    if (g_sess_status != 2) RETB(false);
    hval enc = hpbi_session_encode();
    if (g_sess_h_write.tag == HV_CLO) {
        hval idv = hp_of_str(hp_str_cstr(g_sess_id));
        hp_val_rc_inc(idv); hp_val_rc_inc(enc);
        hval args[2] = { idv, enc };
        hval r = hp_closure_call(g_sess_h_write.u.p, 2, args);
        hp_val_rc_dec(r); hp_val_rc_dec(idv);
    } else {
        char fp[512];
        hp_sess_file_path(g_sess_id, fp, sizeof fp);
        FILE *f = fopen(fp, "wb");
        if (f && enc.tag == HV_STR) { fwrite(enc.u.s->data, 1, enc.u.s->len, f); fclose(f); }
        else if (f) fclose(f);
    }
    hp_val_rc_dec(enc);
    g_sess_status = 1;
    RETB(true);
}

hval hpbi_session_commit(void) { return hpbi_session_write_close(); }

hval hpbi_session_abort(void) {
    if (g_sess_status != 2) RETB(false);
    if (g_sess_snapshot[0]) {
        hval sv = hp_of_str(hp_str_cstr(g_sess_snapshot));
        hpbi_session_decode(sv);
        hp_val_rc_dec(sv);
    }
    g_sess_status = 1;
    RETB(true);
}

hval hpbi_session_reset(void) {
    if (g_sess_status != 2) RETB(false);
    if (g_sess_snapshot[0]) {
        hval sv = hp_of_str(hp_str_cstr(g_sess_snapshot));
        hpbi_session_decode(sv);
        hp_val_rc_dec(sv);
    } else if (g_sess_data) {
        hp_val_rc_dec(hp_of_arr(g_sess_data));
        g_sess_data = hp_arr_new();
    }
    RETB(true);
}

hval hpbi_session_unset(void) {
    if (g_sess_data) hp_val_rc_dec(hp_of_arr(g_sess_data));
    g_sess_data = hp_arr_new();
    RETB(true);
}

hval hpbi_session_destroy(void) {
    if (g_sess_status != 2) RETB(false);
    if (g_sess_h_destroy.tag == HV_CLO) {
        hval idv = hp_of_str(hp_str_cstr(g_sess_id));
        hp_val_rc_inc(idv);
        hval args[1] = { idv };
        hval r = hp_closure_call(g_sess_h_destroy.u.p, 1, args);
        hp_val_rc_dec(r); hp_val_rc_dec(idv);
    } else if (g_sess_id[0]) {
        char fp[512];
        hp_sess_file_path(g_sess_id, fp, sizeof fp);
        remove(fp);
    }
    hpbi_session_unset();
    g_sess_status = 1;
    RETB(true);
}

hval hpbi_session_regenerate_id(hval delv) {
    if (g_sess_status != 2) RETB(false);
    bool del = delv.tag != HV_NULL && hp_val_to_bool(delv);
    if (del && g_sess_id[0]) {
        char fp[512];
        hp_sess_file_path(g_sess_id, fp, sizeof fp);
        remove(fp);
    }
    hp_sess_gen_id("", g_sess_id, sizeof g_sess_id);
    RETB(true);
}

hval hpbi_session_gc(void) {
#if !defined(_WIN32)
    DIR *d = opendir(g_sess_save_path);
    if (!d) RETI(0);
    int64_t removed = 0;
    time_t now = time(NULL);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "sess_", 5) != 0) continue;
        char fp[512];
        snprintf(fp, sizeof fp, "%s/%s", g_sess_save_path, ent->d_name);
        struct stat st;
        if (stat(fp, &st) == 0 && now - st.st_mtime > 1440) {
            if (unlink(fp) == 0) removed++;
        }
    }
    closedir(d);
    RETI(removed);
#else
    RETI(0);
#endif
}

hval hpbi_session_register_shutdown(void) { return hp_null; }

hval hpbi_session_set_save_handler(hval a0, hval a1, hval a2, hval a3, hval a4,
                                   hval a5, hval a6, hval a7, hval a8) {
    (void)a6; (void)a7; (void)a8;
    hp_xml_set_cb(&g_sess_h_open, a0);
    hp_xml_set_cb(&g_sess_h_close, a1);
    hp_xml_set_cb(&g_sess_h_read, a2);
    hp_xml_set_cb(&g_sess_h_write, a3);
    hp_xml_set_cb(&g_sess_h_destroy, a4);
    hp_xml_set_cb(&g_sess_h_gc, a5);
    RETB(true);
}

/* =====================================================================
 * 8. HTTP / Headers / Cookies / Output (16)
 * ===================================================================== */

#define HP_MAX_HEADERS 128
static _Thread_local char g_resp_headers[HP_MAX_HEADERS][512];
static _Thread_local int g_resp_header_count = 0;
static _Thread_local int g_http_resp_code = 200;
static _Thread_local bool g_headers_sent = false;
static _Thread_local bool g_ob_implicit = false;
static _Thread_local hval g_header_cb = { .tag = HV_NULL };
static _Thread_local char g_last_http_headers[HP_MAX_HEADERS][256];
static _Thread_local int g_last_http_hdr_count = 0;
static _Thread_local harr *g_rewrite_vars = NULL;

hval hpbi_header(hval hdrv, hval repv, hval codev) {
    hstr *h = hp_std_as_str(hdrv);
    bool rep = repv.tag == HV_NULL ? true : hp_val_to_bool(repv);
    if (codev.tag != HV_NULL && hp_val_to_int(codev) > 0)
        g_http_resp_code = (int)hp_val_to_int(codev);
    /* HTTP/1.x status line */
    if (strncasecmp(h->data, "HTTP/", 5) == 0) {
        const char *sp = strchr(h->data, ' ');
        if (sp) {
            int sc = atoi(sp + 1);
            if (sc >= 100 && sc <= 599) g_http_resp_code = sc;
        }
    }
    if (rep) {
        const char *colon = strchr(h->data, ':');
        if (colon) {
            size_t nlen = (size_t)(colon - h->data);
            for (int i = 0; i < g_resp_header_count; i++) {
                if (strncasecmp(g_resp_headers[i], h->data, nlen) == 0 &&
                    g_resp_headers[i][nlen] == ':') {
                    snprintf(g_resp_headers[i], sizeof g_resp_headers[i], "%.*s", (int)h->len, h->data);
                    return hp_null;
                }
            }
        }
    }
    if (g_resp_header_count < HP_MAX_HEADERS) {
        snprintf(g_resp_headers[g_resp_header_count++], sizeof g_resp_headers[0],
                 "%.*s", (int)h->len, h->data);
    }
    return hp_null;
}

hval hpbi_header_remove(hval namev) {
    if (namev.tag == HV_NULL) { g_resp_header_count = 0; return hp_null; }
    hstr *n = hp_std_as_str(namev);
    int w = 0;
    for (int i = 0; i < g_resp_header_count; i++) {
        if (strncasecmp(g_resp_headers[i], n->data, n->len) == 0 &&
            g_resp_headers[i][n->len] == ':') continue;
        if (w != i) strcpy(g_resp_headers[w], g_resp_headers[i]);
        w++;
    }
    g_resp_header_count = w;
    return hp_null;
}

hval hpbi_header_register_callback(hval cb) {
    hp_xml_set_cb(&g_header_cb, cb);
    RETB(true);
}

hval hpbi_headers_sent(hval filev, hval linev) {
    (void)filev; (void)linev;
    RETB(g_headers_sent);
}

hval hpbi_headers_list(void) {
    harr *a = hp_arr_new();
    for (int i = 0; i < g_resp_header_count; i++)
        hp_arr_push_take(a, hp_of_str(hp_str_cstr(g_resp_headers[i])));
    return hp_of_arr(a);
}

hval hpbi_http_response_code(hval codev) {
    int prev = g_http_resp_code;
    if (codev.tag != HV_NULL) {
        int nc = (int)hp_val_to_int(codev);
        if (nc >= 100 && nc <= 599) g_http_resp_code = nc;
    }
    RETI(prev);
}

static hval hp_format_cookie(hval namev, hval valv, hval optsv, hval pathv,
                             hval domv, hval secv, hval httpv, bool raw) {
    hstr *nm = hp_std_as_str(namev);
    hstr *val = valv.tag == HV_NULL ? hp_str_lit("") : hp_std_as_str(valv);
    int64_t exp = 0;
    const char *path = "", *dom = "", *samesite = "";
    bool sec = false, httponly = false;
    if (optsv.tag == HV_ARR) {
        harr *m = optsv.u.a;
        hval v;
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("expires")))).tag != HV_NULL) exp = hp_val_to_int(v);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("path")))).tag != HV_NULL) path = hp_std_as_str(v)->data;
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("domain")))).tag != HV_NULL) dom = hp_std_as_str(v)->data;
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("secure")))).tag != HV_NULL) sec = hp_val_to_bool(v);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("httponly")))).tag != HV_NULL) httponly = hp_val_to_bool(v);
        if ((v = hp_arr_get(m, hp_of_str(hp_str_lit("samesite")))).tag != HV_NULL) samesite = hp_std_as_str(v)->data;
    } else {
        if (optsv.tag != HV_NULL) exp = hp_val_to_int(optsv);
        if (pathv.tag != HV_NULL) path = hp_std_as_str(pathv)->data;
        if (domv.tag != HV_NULL) dom = hp_std_as_str(domv)->data;
        if (secv.tag != HV_NULL) sec = hp_val_to_bool(secv);
        if (httpv.tag != HV_NULL) httponly = hp_val_to_bool(httpv);
    }
    Buf b; buf_init(&b);
    hbuf_printf(&b, "Set-Cookie: %s=", nm->data);
    if (raw) {
        hbuf_write(&b, val->data, val->len);
    } else {
        for (size_t i = 0; i < val->len; i++) {
            unsigned char c = (unsigned char)val->data[i];
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') hbuf_putc(&b, (char)c);
            else hbuf_printf(&b, "%%%02X", c);
        }
    }
    if (exp > 0) {
        time_t t = (time_t)exp;
        struct tm gtm;
#if !defined(_WIN32)
        gmtime_r(&t, &gtm);
#else
        gmtime_s(&gtm, &t);
#endif
        char dbuf[64];
        strftime(dbuf, sizeof dbuf, "%a, %d %b %Y %H:%M:%S GMT", &gtm);
        hbuf_printf(&b, "; Expires=%s", dbuf);
    }
    if (path && *path) hbuf_printf(&b, "; Path=%s", path);
    if (dom && *dom) hbuf_printf(&b, "; Domain=%s", dom);
    if (sec) hbuf_puts(&b, "; Secure");
    if (httponly) hbuf_puts(&b, "; HttpOnly");
    if (samesite && *samesite) hbuf_printf(&b, "; SameSite=%s", samesite);
    hval hv = hp_of_str(hp_str_new(b.data ? b.data : "", b.len));
    buf_free(&b);
    hpbi_header(hv, hp_of_bool(false), hp_null);
    hp_val_rc_dec(hv);
    RETB(true);
}

hval hpbi_setcookie(hval namev, hval valv, hval optsv, hval pathv, hval domv, hval secv, hval httpv) {
    return hp_format_cookie(namev, valv, optsv, pathv, domv, secv, httpv, false);
}

hval hpbi_setrawcookie(hval namev, hval valv, hval optsv, hval pathv, hval domv, hval secv, hval httpv) {
    return hp_format_cookie(namev, valv, optsv, pathv, domv, secv, httpv, true);
}

hval hpbi_http_get_last_response_headers(void) {
    if (g_last_http_hdr_count <= 0) return hp_null;
    harr *a = hp_arr_new();
    for (int i = 0; i < g_last_http_hdr_count; i++)
        hp_arr_push_take(a, hp_of_str(hp_str_cstr(g_last_http_headers[i])));
    return hp_of_arr(a);
}

hval hpbi_http_clear_last_response_headers(void) {
    g_last_http_hdr_count = 0;
    return hp_null;
}

hval hpbi_request_parse_body(hval optsv) {
    (void)optsv;
    harr *res = hp_arr_new();
    hp_arr_push_take(res, hp_of_arr(hp_arr_new()));
    hp_arr_push_take(res, hp_of_arr(hp_arr_new()));
    return hp_of_arr(res);
}

hval hpbi_ob_get_status(hval fullv) {
    bool full = fullv.tag != HV_NULL && hp_val_to_bool(fullv);
    if (!full) {
        if (g_ob_depth <= 0) return hp_of_arr(hp_arr_new());
        int idx = g_ob_depth - 1;
        harr *m = hp_arr_new();
        hp_arr_set_take(m, hp_of_str(hp_str_lit("name")), hp_of_str(hp_str_cstr(g_ob_stack[idx].name)));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("type")), hp_of_int(0));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("flags")), hp_of_int(112));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("level")), hp_of_int(idx));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("chunk_size")), hp_of_int(0));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("buffer_size")), hp_of_int(16384));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("buffer_used")), hp_of_int((int64_t)g_ob_stack[idx].buf.len));
        return hp_of_arr(m);
    }
    harr *list = hp_arr_new();
    for (int i = 0; i < g_ob_depth; i++) {
        harr *m = hp_arr_new();
        hp_arr_set_take(m, hp_of_str(hp_str_lit("name")), hp_of_str(hp_str_cstr(g_ob_stack[i].name)));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("type")), hp_of_int(0));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("flags")), hp_of_int(112));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("level")), hp_of_int(i));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("chunk_size")), hp_of_int(0));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("buffer_size")), hp_of_int(16384));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("buffer_used")), hp_of_int((int64_t)g_ob_stack[i].buf.len));
        hp_arr_push_take(list, hp_of_arr(m));
    }
    return hp_of_arr(list);
}

hval hpbi_ob_implicit_flush(hval enablev) {
    bool en = enablev.tag == HV_NULL ? true : hp_val_to_bool(enablev);
    g_ob_implicit = en;
    if (en) fflush(stdout);
    return hp_null;
}

hval hpbi_output_add_rewrite_var(hval namev, hval valv) {
    if (!g_rewrite_vars) g_rewrite_vars = hp_arr_new();
    hstr *n = hp_std_as_str(namev);
    hstr *v = hp_std_as_str(valv);
    hp_arr_set_take(g_rewrite_vars, hp_of_str(hp_str_copy(n)), hp_of_str(hp_str_copy(v)));
    RETB(true);
}

hval hpbi_output_reset_rewrite_vars(void) {
    if (g_rewrite_vars) { hp_val_rc_dec(hp_of_arr(g_rewrite_vars)); g_rewrite_vars = NULL; }
    RETB(true);
}

hval hpbi_flush(void) {
    fflush(stdout);
    return hp_null;
}

/* =====================================================================
 * 9. Streams & Sockets (48)
 * ===================================================================== */

#define HP_CTX_MAX 32
typedef struct {
    bool used;
    harr *options;
    harr *params;
} HpStreamCtx;

static HpStreamCtx g_stream_ctxs[HP_CTX_MAX];
static int64_t g_default_ctx_id = 0;

static bool g_file_is_pipe[HP_MAX_FILES];
static char g_file_uri[HP_MAX_FILES][256];
static bool g_file_is_sock[HP_MAX_FILES];

static HpStreamCtx *hp_ctx_get(hval cv) {
    int64_t id = hp_val_to_int(cv);
    if (id <= 0 || id >= HP_CTX_MAX || !g_stream_ctxs[id].used) return NULL;
    return &g_stream_ctxs[id];
}

static int hp_ctx_alloc(harr *opts, harr *params) {
    for (int i = 1; i < HP_CTX_MAX; i++) {
        if (!g_stream_ctxs[i].used) {
            g_stream_ctxs[i].used = true;
            g_stream_ctxs[i].options = opts ? opts : hp_arr_new();
            g_stream_ctxs[i].params = params ? params : hp_arr_new();
            return i;
        }
    }
    return 0;
}

hval hpbi_stream_context_create(hval optsv, hval paramsv) {
    harr *opts = hp_arr_new();
    harr *params = hp_arr_new();
    if (optsv.tag == HV_ARR) {
        harr *s = optsv.u.a;
        for (size_t i = 0; i < s->len; i++) {
            hval k = s->is_map ? s->keys[i] : hp_of_int((int64_t)i);
            hp_val_rc_inc(k); hp_val_rc_inc(s->vals[i]);
            hp_arr_set_take(opts, k, s->vals[i]);
        }
    }
    if (paramsv.tag == HV_ARR) {
        harr *s = paramsv.u.a;
        for (size_t i = 0; i < s->len; i++) {
            hval k = s->is_map ? s->keys[i] : hp_of_int((int64_t)i);
            hp_val_rc_inc(k); hp_val_rc_inc(s->vals[i]);
            hp_arr_set_take(params, k, s->vals[i]);
        }
    }
    int id = hp_ctx_alloc(opts, params);
    if (!id) RETB(false);
    RETI(id);
}

hval hpbi_stream_context_set_params(hval ctxv, hval paramsv) {
    HpStreamCtx *c = hp_ctx_get(ctxv);
    if (!c || paramsv.tag != HV_ARR) RETB(false);
    harr *s = paramsv.u.a;
    for (size_t i = 0; i < s->len; i++) {
        hval k = s->is_map ? s->keys[i] : hp_of_int((int64_t)i);
        hp_val_rc_inc(k); hp_val_rc_inc(s->vals[i]);
        hp_arr_set_take(c->params, k, s->vals[i]);
    }
    RETB(true);
}

hval hpbi_stream_context_get_params(hval ctxv) {
    HpStreamCtx *c = hp_ctx_get(ctxv);
    if (!c) RETB(false);
    hp_val_rc_inc(hp_of_arr(c->params));
    return hp_of_arr(c->params);
}

hval hpbi_stream_context_set_option(hval ctxv, hval a1, hval a2, hval a3) {
    HpStreamCtx *c = hp_ctx_get(ctxv);
    if (!c) RETB(false);
    if (a1.tag == HV_ARR) {
        harr *s = a1.u.a;
        for (size_t i = 0; i < s->len; i++) {
            hval k = s->is_map ? s->keys[i] : hp_of_int((int64_t)i);
            hp_val_rc_inc(k); hp_val_rc_inc(s->vals[i]);
            hp_arr_set_take(c->options, k, s->vals[i]);
        }
        RETB(true);
    }
    hval wk = a1;
    hval wv = hp_arr_get(c->options, wk);
    harr *wm;
    if (wv.tag == HV_ARR) wm = wv.u.a;
    else {
        wm = hp_arr_new();
        hp_val_rc_inc(wk);
        hp_arr_set_take(c->options, wk, hp_of_arr(wm));
    }
    hp_val_rc_inc(a2); hp_val_rc_inc(a3);
    hp_arr_set_take(wm, a2, a3);
    RETB(true);
}

hval hpbi_stream_context_set_options(hval ctxv, hval optsv) {
    return hpbi_stream_context_set_option(ctxv, optsv, hp_null, hp_null);
}

hval hpbi_stream_context_get_options(hval ctxv) {
    HpStreamCtx *c = hp_ctx_get(ctxv);
    if (!c) RETB(false);
    hp_val_rc_inc(hp_of_arr(c->options));
    return hp_of_arr(c->options);
}

hval hpbi_stream_context_get_default(hval optsv) {
    if (!g_default_ctx_id) g_default_ctx_id = hp_ctx_alloc(NULL, NULL);
    if (optsv.tag == HV_ARR) hpbi_stream_context_set_options(hp_of_int(g_default_ctx_id), optsv);
    RETI(g_default_ctx_id);
}

hval hpbi_stream_context_set_default(hval optsv) {
    return hpbi_stream_context_get_default(optsv);
}

/* Stream wrappers & filters registry */
#define HP_MAX_WRAPPERS 32
static char g_custom_wrappers[HP_MAX_WRAPPERS][32];
static bool g_custom_wrapper_used[HP_MAX_WRAPPERS];
static bool g_builtin_wrapper_disabled[8];
static const char *const HP_BUILTIN_WRAPPERS[] = { "php", "file", "data", "http", "https", "zlib", NULL };

static char g_custom_filters[HP_MAX_WRAPPERS][64];
static bool g_custom_filter_used[HP_MAX_WRAPPERS];
static int64_t g_next_filter_id = 1;

hval hpbi_stream_wrapper_register(hval protov, hval clsv, hval flagsv) {
    (void)clsv; (void)flagsv;
    hstr *p = hp_std_as_str(protov);
    for (int i = 0; i < HP_MAX_WRAPPERS; i++) {
        if (g_custom_wrapper_used[i] && strcasecmp(g_custom_wrappers[i], p->data) == 0) RETB(false);
    }
    for (int i = 0; i < HP_MAX_WRAPPERS; i++) {
        if (!g_custom_wrapper_used[i]) {
            g_custom_wrapper_used[i] = true;
            snprintf(g_custom_wrappers[i], sizeof g_custom_wrappers[i], "%s", p->data);
            RETB(true);
        }
    }
    RETB(false);
}

hval hpbi_stream_register_wrapper(hval protov, hval clsv, hval flagsv) {
    return hpbi_stream_wrapper_register(protov, clsv, flagsv);
}

hval hpbi_stream_wrapper_unregister(hval protov) {
    hstr *p = hp_std_as_str(protov);
    for (int i = 0; HP_BUILTIN_WRAPPERS[i]; i++) {
        if (strcasecmp(HP_BUILTIN_WRAPPERS[i], p->data) == 0) {
            g_builtin_wrapper_disabled[i] = true; RETB(true);
        }
    }
    for (int i = 0; i < HP_MAX_WRAPPERS; i++) {
        if (g_custom_wrapper_used[i] && strcasecmp(g_custom_wrappers[i], p->data) == 0) {
            g_custom_wrapper_used[i] = false; RETB(true);
        }
    }
    RETB(false);
}

hval hpbi_stream_wrapper_restore(hval protov) {
    hstr *p = hp_std_as_str(protov);
    for (int i = 0; HP_BUILTIN_WRAPPERS[i]; i++) {
        if (strcasecmp(HP_BUILTIN_WRAPPERS[i], p->data) == 0) {
            g_builtin_wrapper_disabled[i] = false; RETB(true);
        }
    }
    RETB(false);
}

hval hpbi_stream_get_wrappers(void) {
    harr *a = hp_arr_new();
    for (int i = 0; HP_BUILTIN_WRAPPERS[i]; i++) {
        if (!g_builtin_wrapper_disabled[i]) hp_arr_push_take(a, hp_of_str(hp_str_cstr(HP_BUILTIN_WRAPPERS[i])));
    }
    for (int i = 0; i < HP_MAX_WRAPPERS; i++) {
        if (g_custom_wrapper_used[i]) hp_arr_push_take(a, hp_of_str(hp_str_cstr(g_custom_wrappers[i])));
    }
    return hp_of_arr(a);
}

hval hpbi_stream_get_transports(void) {
    harr *a = hp_arr_new();
    const char *tr[] = { "tcp", "udp", "unix", "udg", NULL };
    for (int i = 0; tr[i]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(tr[i])));
    return hp_of_arr(a);
}

hval hpbi_stream_get_filters(void) {
    harr *a = hp_arr_new();
    const char *fl[] = { "zlib.*", "string.rot13", "string.toupper", "string.tolower", "convert.base64-*", NULL };
    for (int i = 0; fl[i]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(fl[i])));
    for (int i = 0; i < HP_MAX_WRAPPERS; i++) {
        if (g_custom_filter_used[i]) hp_arr_push_take(a, hp_of_str(hp_str_cstr(g_custom_filters[i])));
    }
    return hp_of_arr(a);
}

hval hpbi_stream_filter_register(hval namev, hval clsv) {
    (void)clsv;
    hstr *n = hp_std_as_str(namev);
    for (int i = 0; i < HP_MAX_WRAPPERS; i++) {
        if (!g_custom_filter_used[i]) {
            g_custom_filter_used[i] = true;
            snprintf(g_custom_filters[i], sizeof g_custom_filters[i], "%s", n->data);
            RETB(true);
        }
    }
    RETB(false);
}

hval hpbi_stream_filter_prepend(hval sv, hval fnamev, hval rwv, hval paramsv) {
    (void)sv; (void)fnamev; (void)rwv; (void)paramsv;
    RETI(g_next_filter_id++);
}

hval hpbi_stream_filter_append(hval sv, hval fnamev, hval rwv, hval paramsv) {
    (void)sv; (void)fnamev; (void)rwv; (void)paramsv;
    RETI(g_next_filter_id++);
}

hval hpbi_stream_filter_remove(hval fv) {
    RETB(hp_val_to_int(fv) > 0);
}

hval hpbi_stream_bucket_make_writeable(hval brv) {
    (void)brv; return hp_null;
}
hval hpbi_stream_bucket_prepend(hval brv, hval bv) {
    (void)brv; (void)bv; return hp_null;
}
hval hpbi_stream_bucket_append(hval brv, hval bv) {
    (void)brv; (void)bv; return hp_null;
}
hval hpbi_stream_bucket_new(hval sv, hval datav) {
    (void)sv;
    hstr *d = hp_std_as_str(datav);
    harr *b = hp_arr_new();
    hp_arr_set_take(b, hp_of_str(hp_str_lit("data")), hp_of_str(hp_str_copy(d)));
    hp_arr_set_take(b, hp_of_str(hp_str_lit("datalen")), hp_of_int((int64_t)d->len));
    return hp_of_arr(b);
}

hval hpbi_stream_copy_to_stream(hval fromv, hval tov, hval maxv, hval offv) {
    int fi = 0, ti = 0;
    FILE *ff = hp_file_lookup(fromv, &fi);
    FILE *tf = hp_file_lookup(tov, &ti);
    if (!ff || !tf) RETB(false);
    int64_t maxn = (maxv.tag == HV_NULL) ? -1 : hp_val_to_int(maxv);
    int64_t off = (offv.tag == HV_NULL) ? -1 : hp_val_to_int(offv);
    if (off >= 0) { fseek(ff, (long)off, SEEK_SET); hp_file_reset_rbuf(fi); }
    char buf[8192];
    int64_t total = 0;
    while (maxn < 0 || total < maxn) {
        size_t want = sizeof buf;
        if (maxn >= 0 && (int64_t)want > maxn - total) want = (size_t)(maxn - total);
        size_t got = fread(buf, 1, want, ff);
        if (got == 0) break;
        fwrite(buf, 1, got, tf);
        total += (int64_t)got;
    }
    fflush(tf);
    RETI(total);
}

hval hpbi_stream_get_contents(hval sv, hval maxv, hval offv) {
    int idx = 0;
    FILE *f = hp_file_lookup(sv, &idx);
    if (!f) RETB(false);
    int64_t maxn = (maxv.tag == HV_NULL) ? -1 : hp_val_to_int(maxv);
    int64_t off = (offv.tag == HV_NULL) ? -1 : hp_val_to_int(offv);
    if (off >= 0) { fseek(f, (long)off, SEEK_SET); hp_file_reset_rbuf(idx); }
    Buf out; buf_init(&out);
    char buf[4096];
    int64_t total = 0;
    while (maxn < 0 || total < maxn) {
        size_t want = sizeof buf;
        if (maxn >= 0 && (int64_t)want > maxn - total) want = (size_t)(maxn - total);
        size_t got = fread(buf, 1, want, f);
        if (got == 0) break;
        hbuf_write(&out, buf, got);
        total += (int64_t)got;
    }
    hstr *r = hp_str_new(out.data ? out.data : "", out.len);
    buf_free(&out);
    RETS(r);
}

hval hpbi_stream_get_line(hval sv, hval len_v, hval end_v) {
    int idx = 0;
    FILE *f = hp_file_lookup(sv, &idx);
    if (!f) RETB(false);
    int64_t maxl = hp_val_to_int(len_v);
    const char *ending = end_v.tag == HV_NULL ? "" : hp_std_as_str(end_v)->data;
    size_t elen = strlen(ending);
    Buf out; buf_init(&out);
    while (maxl <= 0 || (int64_t)out.len < maxl) {
        int ch = fgetc(f);
        if (ch == EOF) break;
        hbuf_putc(&out, (char)ch);
        if (elen > 0 && out.len >= elen &&
            memcmp(out.data + out.len - elen, ending, elen) == 0) {
            out.len -= elen;
            break;
        }
    }
    hstr *r = hp_str_new(out.data ? out.data : "", out.len);
    buf_free(&out);
    RETS(r);
}

hval hpbi_stream_get_meta_data(hval sv) {
    int idx = 0;
    FILE *f = hp_file_lookup(sv, &idx);
    if (!f) RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("timed_out")), hp_of_bool(false));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("blocked")), hp_of_bool(true));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("eof")), hp_of_bool(feof(f) != 0));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("unread_bytes")), hp_of_int(0));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("stream_type")),
                    hp_of_str(hp_str_lit(g_file_is_sock[idx] ? "tcp_socket" : "STDIO")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("wrapper_type")), hp_of_str(hp_str_lit("plainfile")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("mode")), hp_of_str(hp_str_lit("r+")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("seekable")), hp_of_bool(!g_file_is_sock[idx] && !g_file_is_pipe[idx]));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("uri")), hp_of_str(hp_str_cstr(g_file_uri[idx])));
    return hp_of_arr(m);
}

hval hpbi_socket_get_status(hval sv) { return hpbi_stream_get_meta_data(sv); }

hval hpbi_stream_supports_lock(hval sv) {
    int idx = 0;
    FILE *f = hp_file_lookup(sv, &idx);
    RETB(f && !g_file_is_sock[idx] && !g_file_is_pipe[idx]);
}

hval hpbi_stream_set_write_buffer(hval sv, hval szv) {
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETI(-1);
    int64_t sz = hp_val_to_int(szv);
    RETI(setvbuf(f, NULL, sz == 0 ? _IONBF : _IOFBF, sz > 0 ? (size_t)sz : 0) == 0 ? 0 : -1);
}

hval hpbi_set_file_buffer(hval sv, hval szv) { return hpbi_stream_set_write_buffer(sv, szv); }

hval hpbi_stream_set_read_buffer(hval sv, hval szv) { return hpbi_stream_set_write_buffer(sv, szv); }

hval hpbi_stream_set_chunk_size(hval sv, hval szv) {
    (void)sv;
    int64_t sz = hp_val_to_int(szv);
    RETI(sz > 0 ? sz : 8192);
}

hval hpbi_stream_set_timeout(hval sv, hval secv, hval usecv) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETB(false);
    struct timeval tv;
    tv.tv_sec = (time_t)hp_val_to_int(secv);
    tv.tv_usec = usecv.tag == HV_NULL ? 0 : (suseconds_t)hp_val_to_int(usecv);
    (void)setsockopt(fileno(f), SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    (void)setsockopt(fileno(f), SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    RETB(true);
#else
    (void)sv; (void)secv; (void)usecv; RETB(false);
#endif
}

hval hpbi_socket_set_timeout(hval sv, hval secv, hval usecv) {
    return hpbi_stream_set_timeout(sv, secv, usecv);
}

hval hpbi_socket_set_blocking(hval sv, hval blockv) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETB(false);
    int fd = fileno(f);
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0) RETB(false);
    if (hp_val_to_bool(blockv)) fl &= ~O_NONBLOCK;
    else fl |= O_NONBLOCK;
    RETB(fcntl(fd, F_SETFL, fl) == 0);
#else
    (void)sv; (void)blockv; RETB(false);
#endif
}

hval hpbi_stream_is_local(hval sv) {
    if (sv.tag == HV_STR) {
        RETB(strstr(sv.u.s->data, "://") == NULL || strncasecmp(sv.u.s->data, "file://", 7) == 0);
    }
    int idx = 0;
    FILE *f = hp_file_lookup(sv, &idx);
    RETB(f && !g_file_is_sock[idx]);
}

hval hpbi_stream_isatty(hval sv) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETB(false);
    RETB(isatty(fileno(f)) != 0);
#else
    (void)sv; RETB(false);
#endif
}

hval hpbi_stream_resolve_include_path(hval fnv) {
    hstr *fn = hp_std_as_str(fnv);
#if !defined(_WIN32)
    char rp[PATH_MAX];
    if (realpath(fn->data, rp)) RETS(hp_str_cstr(rp));
#endif
    HpIniEntry *e = hp_ini_find("include_path");
    if (e && e->val[0]) {
        char copy[256]; snprintf(copy, sizeof copy, "%s", e->val);
        char *tok = strtok(copy, ":");
        while (tok) {
            char cand[512];
            snprintf(cand, sizeof cand, "%s/%s", tok, fn->data);
            FILE *f = fopen(cand, "rb");
            if (f) { fclose(f); RETS(hp_str_cstr(cand)); }
            tok = strtok(NULL, ":");
        }
    }
    RETB(false);
}

hval hpbi_stream_socket_pair(hval domv, hval typev, hval protov) {
#if !defined(_WIN32)
    int dom = (int)hp_val_to_int(domv);
    int typ = (int)hp_val_to_int(typev);
    int proto = (int)hp_val_to_int(protov);
    if (dom == 0) dom = AF_UNIX;
    if (typ == 0) typ = SOCK_STREAM;
    int sv[2] = { -1, -1 };
    if (socketpair(dom, typ, proto, sv) != 0) RETB(false);
    FILE *f0 = fdopen(sv[0], "r+");
    FILE *f1 = fdopen(sv[1], "r+");
    if (!f0 || !f1) {
        if (f0) fclose(f0); else close(sv[0]);
        if (f1) fclose(f1); else close(sv[1]);
        RETB(false);
    }
    setvbuf(f0, NULL, _IONBF, 0);
    setvbuf(f1, NULL, _IONBF, 0);
    int i0 = hp_file_register(f0);
    int i1 = hp_file_register(f1);
    if (i0 <= 0 || i1 <= 0) {
        fclose(f0); fclose(f1);
        RETB(false);
    }
    g_file_is_sock[i0] = true; g_file_is_sock[i1] = true;
    harr *a = hp_arr_new();
    hp_arr_push_take(a, hp_of_int(i0));
    hp_arr_push_take(a, hp_of_int(i1));
    return hp_of_arr(a);
#else
    (void)domv; (void)typev; (void)protov; RETB(false);
#endif
}

hval hpbi_stream_socket_get_name(hval sv, hval peerv) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETB(false);
    int fd = fileno(f);
    struct sockaddr_storage ss;
    socklen_t sl = sizeof ss;
    int rc = hp_val_to_bool(peerv) ? getpeername(fd, (struct sockaddr *)&ss, &sl)
                                   : getsockname(fd, (struct sockaddr *)&ss, &sl);
    if (rc != 0) RETB(false);
    if (ss.ss_family == AF_INET) {
        struct sockaddr_in *in = (struct sockaddr_in *)&ss;
        char ip[64]; inet_ntop(AF_INET, &in->sin_addr, ip, sizeof ip);
        char out[96]; snprintf(out, sizeof out, "%s:%d", ip, ntohs(in->sin_port));
        RETS(hp_str_cstr(out));
    }
    if (ss.ss_family == AF_INET6) {
        struct sockaddr_in6 *in6 = (struct sockaddr_in6 *)&ss;
        char ip[64]; inet_ntop(AF_INET6, &in6->sin6_addr, ip, sizeof ip);
        char out[96]; snprintf(out, sizeof out, "[%s]:%d", ip, ntohs(in6->sin6_port));
        RETS(hp_str_cstr(out));
    }
    RETS(hp_str_lit(""));
#else
    (void)sv; (void)peerv; RETB(false);
#endif
}

hval hpbi_stream_socket_shutdown(hval sv, hval modev) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETB(false);
    fflush(f);
    int mode = (int)hp_val_to_int(modev);
    RETB(shutdown(fileno(f), mode) == 0);
#else
    (void)sv; (void)modev; RETB(false);
#endif
}

hval hpbi_stream_socket_recvfrom(hval sv, hval lenv, hval flagsv, hval addrv) {
#if !defined(_WIN32)
    (void)addrv;
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETB(false);
    size_t n = (size_t)hp_val_to_int(lenv);
    if (n == 0) RETS(hp_str_lit(""));
    char *buf = malloc(n);
    int flags = flagsv.tag == HV_NULL ? 0 : (int)hp_val_to_int(flagsv);
    ssize_t got = recvfrom(fileno(f), buf, n, flags, NULL, NULL);
    if (got < 0) { free(buf); RETB(false); }
    hstr *r = hp_str_new(buf, (size_t)got);
    free(buf);
    RETS(r);
#else
    (void)sv; (void)lenv; (void)flagsv; (void)addrv; RETB(false);
#endif
}

hval hpbi_stream_socket_sendto(hval sv, hval datav, hval flagsv, hval addrv) {
#if !defined(_WIN32)
    (void)addrv;
    FILE *f = hp_file_lookup(sv, NULL);
    if (!f) RETI(-1);
    hstr *d = hp_std_as_str(datav);
    int flags = flagsv.tag == HV_NULL ? 0 : (int)hp_val_to_int(flagsv);
    ssize_t sent = send(fileno(f), d->data, d->len, flags);
    RETI((int64_t)sent);
#else
    (void)sv; (void)datav; (void)flagsv; (void)addrv; RETI(-1);
#endif
}

hval hpbi_stream_select(hval readv, hval writev, hval exceptv, hval secv, hval usecv) {
#if !defined(_WIN32)
    fd_set rf, wf, ef;
    FD_ZERO(&rf); FD_ZERO(&wf); FD_ZERO(&ef);
    int maxfd = -1;
    if (readv.tag == HV_ARR) {
        for (size_t i = 0; i < readv.u.a->len; i++) {
            FILE *f = hp_file_lookup(readv.u.a->vals[i], NULL);
            if (f) { int fd = fileno(f); FD_SET(fd, &rf); if (fd > maxfd) maxfd = fd; }
        }
    }
    if (writev.tag == HV_ARR) {
        for (size_t i = 0; i < writev.u.a->len; i++) {
            FILE *f = hp_file_lookup(writev.u.a->vals[i], NULL);
            if (f) { int fd = fileno(f); FD_SET(fd, &wf); if (fd > maxfd) maxfd = fd; }
        }
    }
    if (exceptv.tag == HV_ARR) {
        for (size_t i = 0; i < exceptv.u.a->len; i++) {
            FILE *f = hp_file_lookup(exceptv.u.a->vals[i], NULL);
            if (f) { int fd = fileno(f); FD_SET(fd, &ef); if (fd > maxfd) maxfd = fd; }
        }
    }
    if (maxfd < 0) RETI(0);
    struct timeval tv, *tvp = NULL;
    if (secv.tag != HV_NULL) {
        tv.tv_sec = (time_t)hp_val_to_int(secv);
        tv.tv_usec = usecv.tag == HV_NULL ? 0 : (suseconds_t)hp_val_to_int(usecv);
        tvp = &tv;
    }
    int rc = select(maxfd + 1, &rf, &wf, &ef, tvp);
    RETI(rc);
#else
    (void)readv; (void)writev; (void)exceptv; (void)secv; (void)usecv; RETI(0);
#endif
}

hval hpbi_fsockopen(hval hostv, hval portv, hval errnov, hval errstrv, hval timeoutv) {
#if !defined(_WIN32)
    (void)errnov; (void)errstrv; (void)timeoutv;
    hstr *h = hp_std_as_str(hostv);
    const char *host = h->data;
    int port = portv.tag == HV_NULL ? -1 : (int)hp_val_to_int(portv);
    if (strncmp(host, "tcp://", 6) == 0) host += 6;
    char hbuf[232]; snprintf(hbuf, sizeof hbuf, "%s", host);
    char *colon = strrchr(hbuf, ':');
    if (colon && port <= 0) { *colon = 0; port = atoi(colon + 1); }
    char pbuf[16]; snprintf(pbuf, sizeof pbuf, "%d", port > 0 ? port : 80);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(hbuf, pbuf, &hints, &res) != 0 || !res) RETB(false);
    int fd = -1;
    for (struct addrinfo *p = res; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
        close(fd); fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) RETB(false);
    FILE *f = fdopen(fd, "r+");
    if (!f) { close(fd); RETB(false); }
    setvbuf(f, NULL, _IONBF, 0);
    int idx = hp_file_register(f);
    if (idx <= 0) { fclose(f); RETB(false); }
    g_file_is_sock[idx] = true;
    snprintf(g_file_uri[idx], sizeof g_file_uri[idx], "%s:%s", hbuf, pbuf);
    RETI(idx);
#else
    (void)hostv; (void)portv; (void)errnov; (void)errstrv; (void)timeoutv; RETB(false);
#endif
}

hval hpbi_pfsockopen(hval hostv, hval portv, hval errnov, hval errstrv, hval timeoutv) {
    return hpbi_fsockopen(hostv, portv, errnov, errstrv, timeoutv);
}

hval hpbi_get_headers(hval urlv, hval assocv, hval ctxv) {
    (void)ctxv;
#if !defined(_WIN32)
    hstr *u = hp_std_as_str(urlv);
    const char *p = u->data;
    if (strncmp(p, "http://", 7) != 0) RETB(false);
    p += 7;
    const char *slash = strchr(p, '/');
    char hostport[256];
    const char *path = slash ? slash : "/";
    if (slash) {
        size_t hl = (size_t)(slash - p);
        if (hl >= sizeof hostport) hl = sizeof hostport - 1;
        memcpy(hostport, p, hl); hostport[hl] = 0;
    } else snprintf(hostport, sizeof hostport, "%s", p);
    hval hpv = hp_of_str(hp_str_cstr(hostport));
    hval sock = hpbi_fsockopen(hpv, hp_of_int(80), hp_null, hp_null, hp_null);
    hp_val_rc_dec(hpv);
    if (sock.tag != HV_INT) RETB(false);
    FILE *f = hp_file_lookup(sock, NULL);
    if (!f) RETB(false);
    fprintf(f, "HEAD %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", path, hostport);
    fflush(f);
    bool assoc = assocv.tag != HV_NULL && hp_val_to_bool(assocv);
    harr *out = hp_arr_new();
    char line[512];
    g_last_http_hdr_count = 0;
    while (fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == '\n')) line[--l] = 0;
        if (l == 0) break;
        if (g_last_http_hdr_count < HP_MAX_HEADERS)
            snprintf(g_last_http_headers[g_last_http_hdr_count++], sizeof g_last_http_headers[0], "%s", line);
        if (assoc) {
            char *col = strchr(line, ':');
            if (col) {
                *col = 0;
                const char *val = col + 1;
                while (*val == ' ' || *val == '\t') val++;
                hp_arr_set_take(out, hp_of_str(hp_str_cstr(line)), hp_of_str(hp_str_cstr(val)));
                continue;
            }
        }
        hp_arr_push_take(out, hp_of_str(hp_str_cstr(line)));
    }
    int idx = (int)sock.u.i;
    fclose(f);
    g_file_open[idx] = false; g_files[idx] = NULL; g_file_is_sock[idx] = false;
    return hp_of_arr(out);
#else
    (void)urlv; (void)assocv; RETB(false);
#endif
}

/* =====================================================================
 * 10. Core standard utilities (70)
 * ===================================================================== */

/* --- 10a. Images & HTML / Code --- */

hval hpbi_image_type_to_mime_type(hval tv) {
    switch ((int)hp_val_to_int(tv)) {
    case 1: RETS(hp_str_lit("image/gif"));
    case 2: RETS(hp_str_lit("image/jpeg"));
    case 3: RETS(hp_str_lit("image/png"));
    case 4: RETS(hp_str_lit("application/x-shockwave-flash"));
    case 5: RETS(hp_str_lit("image/psd"));
    case 6: RETS(hp_str_lit("image/bmp"));
    case 7: case 8: RETS(hp_str_lit("image/tiff"));
    case 17: RETS(hp_str_lit("image/vnd.microsoft.icon"));
    case 18: RETS(hp_str_lit("image/webp"));
    case 19: RETS(hp_str_lit("image/avif"));
    default: RETS(hp_str_lit("application/octet-stream"));
    }
}

hval hpbi_image_type_to_extension(hval tv, hval dotv) {
    bool dot = dotv.tag == HV_NULL ? true : hp_val_to_bool(dotv);
    const char *e = NULL;
    switch ((int)hp_val_to_int(tv)) {
    case 1: e = "gif"; break;
    case 2: e = "jpeg"; break;
    case 3: e = "png"; break;
    case 6: e = "bmp"; break;
    case 7: case 8: e = "tiff"; break;
    case 17: e = "ico"; break;
    case 18: e = "webp"; break;
    case 19: e = "avif"; break;
    default: RETB(false);
    }
    if (!dot) RETS(hp_str_cstr(e));
    char buf[16]; snprintf(buf, sizeof buf, ".%s", e);
    RETS(hp_str_cstr(buf));
}

static hval hp_parse_imagesize(const unsigned char *d, size_t n) {
    int w = 0, h = 0, type = 0;
    const char *mime = NULL;
    if (n >= 24 && memcmp(d, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(d + 12, "IHDR", 4) == 0) {
        w = (int)(((uint32_t)d[16] << 24) | ((uint32_t)d[17] << 16) | ((uint32_t)d[18] << 8) | d[19]);
        h = (int)(((uint32_t)d[20] << 24) | ((uint32_t)d[21] << 16) | ((uint32_t)d[22] << 8) | d[23]);
        type = 3; mime = "image/png";
    } else if (n >= 10 && (memcmp(d, "GIF87a", 6) == 0 || memcmp(d, "GIF89a", 6) == 0)) {
        w = (int)(d[6] | (d[7] << 8));
        h = (int)(d[8] | (d[9] << 8));
        type = 1; mime = "image/gif";
    } else if (n >= 26 && d[0] == 'B' && d[1] == 'M') {
        w = (int)((uint32_t)d[18] | ((uint32_t)d[19] << 8) | ((uint32_t)d[20] << 16) | ((uint32_t)d[21] << 24));
        h = (int)((uint32_t)d[22] | ((uint32_t)d[23] << 8) | ((uint32_t)d[24] << 16) | ((uint32_t)d[25] << 24));
        if (h < 0) h = -h;
        type = 6; mime = "image/bmp";
    } else if (n >= 30 && memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WEBP", 4) == 0) {
        if (memcmp(d + 12, "VP8X", 4) == 0) {
            w = 1 + (int)(d[24] | (d[25] << 8) | (d[26] << 16));
            h = 1 + (int)(d[27] | (d[28] << 8) | (d[29] << 16));
            type = 18; mime = "image/webp";
        } else if (memcmp(d + 12, "VP8 ", 4) == 0 && n >= 30) {
            w = (int)((d[26] | (d[27] << 8)) & 0x3FFF);
            h = (int)((d[28] | (d[29] << 8)) & 0x3FFF);
            type = 18; mime = "image/webp";
        } else if (memcmp(d + 12, "VP8L", 4) == 0 && n >= 25) {
            uint32_t bits = (uint32_t)d[21] | ((uint32_t)d[22] << 8) | ((uint32_t)d[23] << 16) | ((uint32_t)d[24] << 24);
            w = (int)((bits & 0x3FFF) + 1);
            h = (int)(((bits >> 14) & 0x3FFF) + 1);
            type = 18; mime = "image/webp";
        }
    } else if (n >= 4 && d[0] == 0xFF && d[1] == 0xD8) {
        size_t i = 2;
        while (i + 9 < n) {
            if (d[i] != 0xFF) { i++; continue; }
            unsigned char m = d[i + 1];
            if (m == 0xD8 || m == 0xD9 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
            uint16_t sl = (uint16_t)((d[i + 2] << 8) | d[i + 3]);
            if (m >= 0xC0 && m <= 0xC3) {
                h = (int)((d[i + 5] << 8) | d[i + 6]);
                w = (int)((d[i + 7] << 8) | d[i + 8]);
                type = 2; mime = "image/jpeg";
                break;
            }
            if (sl < 2) break;
            i += 2 + sl;
        }
    }
    if (!type) RETB(false);
    harr *a = hp_arr_new();
    hp_arr_set_take(a, hp_of_int(0), hp_of_int(w));
    hp_arr_set_take(a, hp_of_int(1), hp_of_int(h));
    hp_arr_set_take(a, hp_of_int(2), hp_of_int(type));
    char hw[64]; snprintf(hw, sizeof hw, "width=\"%d\" height=\"%d\"", w, h);
    hp_arr_set_take(a, hp_of_int(3), hp_of_str(hp_str_cstr(hw)));
    hp_arr_set_take(a, hp_of_str(hp_str_lit("mime")), hp_of_str(hp_str_cstr(mime)));
    return hp_of_arr(a);
}

hval hpbi_getimagesizefromstring(hval datav, hval infov) {
    (void)infov;
    hstr *d = hp_std_as_str(datav);
    return hp_parse_imagesize((const unsigned char *)d->data, d->len);
}

hval hpbi_getimagesize(hval pathv, hval infov) {
    (void)infov;
    hstr *p = hp_std_as_str(pathv);
    FILE *f = fopen(p->data, "rb");
    if (!f) RETB(false);
    unsigned char buf[65536];
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return hp_parse_imagesize(buf, n);
}

hval hpbi_get_html_translation_table(hval tablev, hval flagsv, hval encv) {
    (void)flagsv; (void)encv;
    int tbl = tablev.tag == HV_NULL ? 0 : (int)hp_val_to_int(tablev);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("\"")), hp_of_str(hp_str_lit("&quot;")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("&")), hp_of_str(hp_str_lit("&amp;")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("<")), hp_of_str(hp_str_lit("&lt;")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit(">")), hp_of_str(hp_str_lit("&gt;")));
    if (tbl == 1) {
        hp_arr_set_take(m, hp_of_str(hp_str_lit("\xC2\xA0")), hp_of_str(hp_str_lit("&nbsp;")));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("\xC2\xA9")), hp_of_str(hp_str_lit("&copy;")));
    }
    return hp_of_arr(m);
}

hval hpbi_get_meta_tags(hval pathv, hval incv) {
    (void)incv;
    hstr *p = hp_std_as_str(pathv);
    FILE *f = fopen(p->data, "rb");
    if (!f) RETB(false);
    Buf b; buf_init(&b);
    char tmp[4096]; size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) hbuf_write(&b, tmp, n);
    fclose(f);
    harr *out = hp_arr_new();
    const char *s = b.data ? b.data : "";
    size_t len = b.len;
    for (size_t i = 0; i + 5 < len; i++) {
        if (s[i] == '<' && strncasecmp(s + i, "<meta", 5) == 0) {
            const char *gt = memchr(s + i, '>', len - i);
            if (!gt) break;
            size_t tlen = (size_t)(gt - (s + i));
            char tag[1024]; if (tlen >= sizeof tag) tlen = sizeof tag - 1;
            memcpy(tag, s + i, tlen); tag[tlen] = 0;
            const char *np = strstr(tag, "name=");
            const char *cp = strstr(tag, "content=");
            if (np && cp) {
                char nq = np[5]; const char *ns = np + 6;
                const char *ne = (nq == '"' || nq == '\'') ? strchr(ns, nq) : NULL;
                char cq = cp[8]; const char *cs = cp + 9;
                const char *ce = (cq == '"' || cq == '\'') ? strchr(cs, cq) : NULL;
                if (ne && ce) {
                    size_t kl = (size_t)(ne - ns);
                    char *klc = hp_xml_fold(ns, kl, false);
                    for (size_t k = 0; k < kl; k++) if (klc[k] >= 'A' && klc[k] <= 'Z') klc[k] = (char)(klc[k] + 32);
                    hp_arr_set_take(out, hp_of_str(hp_str_cstr(klc)), hp_of_str(hp_str_new(cs, (size_t)(ce - cs))));
                    free(klc);
                }
            }
            i = (size_t)(gt - s);
        }
    }
    buf_free(&b);
    return hp_of_arr(out);
}

hval hpbi_php_strip_whitespace(hval pathv) {
    hstr *p = hp_std_as_str(pathv);
    FILE *f = fopen(p->data, "rb");
    if (!f) RETS(hp_str_lit(""));
    Buf src; buf_init(&src);
    char tmp[4096]; size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) hbuf_write(&src, tmp, n);
    fclose(f);
    hval sv = hp_of_str(hp_str_new(src.data ? src.data : "", src.len));
    buf_free(&src);
    hval toks = hpbi_token_get_all(sv, hp_null);
    hp_val_rc_dec(sv);
    Buf out; buf_init(&out);
    bool last_ws = false;
    if (toks.tag == HV_ARR) {
        for (size_t i = 0; i < toks.u.a->len; i++) {
            hval t = toks.u.a->vals[i];
            if (t.tag == HV_STR) { hbuf_write(&out, t.u.s->data, t.u.s->len); last_ws = false; }
            else if (t.tag == HV_ARR && t.u.a->len >= 2) {
                int id = (int)hp_val_to_int(t.u.a->vals[0]);
                hstr *txt = hp_std_as_str(t.u.a->vals[1]);
                if (id == 387 || id == 388) continue;
                if (id == 392) { if (!last_ws) { hbuf_putc(&out, ' '); last_ws = true; } continue; }
                hbuf_write(&out, txt->data, txt->len);
                last_ws = false;
            }
        }
    }
    hp_val_rc_dec(toks);
    hstr *r = hp_str_new(out.data ? out.data : "", out.len);
    buf_free(&out);
    RETS(r);
}

hval hpbi_highlight_string(hval codev, hval retv) {
    bool ret = retv.tag != HV_NULL && hp_val_to_bool(retv);
    hval toks = hpbi_token_get_all(codev, hp_null);
    Buf out; buf_init(&out);
    hbuf_puts(&out, "<pre><code style=\"color:#000000\">");
    if (toks.tag == HV_ARR) {
        for (size_t i = 0; i < toks.u.a->len; i++) {
            hval t = toks.u.a->vals[i];
            if (t.tag == HV_STR) {
                hbuf_puts(&out, "<span style=\"color:#007700\">");
                hp_xml_escape_into(&out, t.u.s->data, t.u.s->len, false);
                hbuf_puts(&out, "</span>");
            } else if (t.tag == HV_ARR && t.u.a->len >= 2) {
                int id = (int)hp_val_to_int(t.u.a->vals[0]);
                hstr *txt = hp_std_as_str(t.u.a->vals[1]);
                const char *col = "#0000BB";
                if (id == 387 || id == 388) col = "#FF8000";
                else if (id == 323) col = "#DD0000";
                else if (id >= 330 && id <= 374) col = "#007700";
                else if (id == 392) { hp_xml_escape_into(&out, txt->data, txt->len, false); continue; }
                hbuf_printf(&out, "<span style=\"color:%s\">", col);
                hp_xml_escape_into(&out, txt->data, txt->len, false);
                hbuf_puts(&out, "</span>");
            }
        }
    }
    hbuf_puts(&out, "</code></pre>");
    hp_val_rc_dec(toks);
    if (ret) {
        hstr *r = hp_str_new(out.data ? out.data : "", out.len);
        buf_free(&out);
        RETS(r);
    }
    hp_stdout_write(out.data ? out.data : "", out.len);
    buf_free(&out);
    RETB(true);
}

hval hpbi_highlight_file(hval pathv, hval retv) {
    hstr *p = hp_std_as_str(pathv);
    FILE *f = fopen(p->data, "rb");
    if (!f) RETB(false);
    Buf b; buf_init(&b);
    char tmp[4096]; size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) hbuf_write(&b, tmp, n);
    fclose(f);
    hval sv = hp_of_str(hp_str_new(b.data ? b.data : "", b.len));
    buf_free(&b);
    hval r = hpbi_highlight_string(sv, retv);
    hp_val_rc_dec(sv);
    return r;
}

hval hpbi_show_source(hval pathv, hval retv) {
    return hpbi_highlight_file(pathv, retv);
}

/* --- 10b. Pipes / Process / FS / Password / Format --- */

hval hpbi_popen(hval cmdv, hval modev) {
    hstr *cmd = hp_std_as_str(cmdv);
    hstr *mode = hp_std_as_str(modev);
#if !defined(_WIN32)
    FILE *f = popen(cmd->data, mode->data);
#else
    FILE *f = _popen(cmd->data, mode->data);
#endif
    if (!f) RETB(false);
    int idx = hp_file_register(f);
    if (idx <= 0) {
#if !defined(_WIN32)
        pclose(f);
#else
        _pclose(f);
#endif
        RETB(false);
    }
    g_file_is_pipe[idx] = true;
    RETI(idx);
}

hval hpbi_pclose(hval hv) {
    int idx = 0;
    FILE *f = hp_file_lookup(hv, &idx);
    if (!f) RETI(-1);
    int rc;
#if !defined(_WIN32)
    rc = g_file_is_pipe[idx] ? pclose(f) : fclose(f);
    if (g_file_is_pipe[idx] && WIFEXITED(rc)) rc = WEXITSTATUS(rc);
#else
    rc = g_file_is_pipe[idx] ? _pclose(f) : fclose(f);
#endif
    g_file_open[idx] = false;
    g_files[idx] = NULL;
    g_file_is_pipe[idx] = false;
    g_file_is_sock[idx] = false;
    RETI(rc);
}

hval hpbi_system(hval cmdv, hval rcv) {
    (void)rcv;
    hstr *cmd = hp_std_as_str(cmdv);
#if !defined(_WIN32)
    FILE *f = popen(cmd->data, "r");
#else
    FILE *f = _popen(cmd->data, "r");
#endif
    if (!f) RETB(false);
    char line[4096];
    char last[4096] = "";
    while (fgets(line, sizeof line, f)) {
        hp_stdout_write(line, strlen(line));
        snprintf(last, sizeof last, "%s", line);
    }
#if !defined(_WIN32)
    pclose(f);
#else
    _pclose(f);
#endif
    size_t l = strlen(last);
    while (l > 0 && (last[l - 1] == '\n' || last[l - 1] == '\r')) last[--l] = 0;
    RETS(hp_str_cstr(last));
}

hval hpbi_fsync(hval hv) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(hv, NULL);
    if (!f) RETB(false);
    fflush(f);
    RETB(fsync(fileno(f)) == 0);
#else
    (void)hv; RETB(true);
#endif
}

hval hpbi_fdatasync(hval hv) {
#if !defined(_WIN32)
    FILE *f = hp_file_lookup(hv, NULL);
    if (!f) RETB(false);
    fflush(f);
#if defined(__linux__)
    RETB(fdatasync(fileno(f)) == 0);
#else
    RETB(fsync(fileno(f)) == 0);
#endif
#else
    (void)hv; RETB(true);
#endif
}

hval hpbi_password_algos(void) {
    harr *a = hp_arr_new();
    hp_arr_push_take(a, hp_of_str(hp_str_lit("2y")));
    hp_arr_push_take(a, hp_of_str(hp_str_lit("hphp")));
    return hp_of_arr(a);
}

hval hpbi_password_get_info(hval hashv) {
    hstr *h = hp_std_as_str(hashv);
    harr *m = hp_arr_new();
    harr *opts = hp_arr_new();
    if (strncmp(h->data, "$hphp$", 6) == 0) {
        int rounds = 0;
        if (sscanf(h->data, "$hphp$%d$", &rounds) == 1)
            hp_arr_set_take(opts, hp_of_str(hp_str_lit("rounds")), hp_of_int(rounds));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algo")), hp_of_str(hp_str_lit("hphp")));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algoName")), hp_of_str(hp_str_lit("hphp-pbkdf2-sha256")));
    } else if (strncmp(h->data, "$2y$", 4) == 0 || strncmp(h->data, "$2b$", 4) == 0 || strncmp(h->data, "$2a$", 4) == 0) {
        int cost = 10;
        if (sscanf(h->data + 4, "%d$", &cost) == 1)
            hp_arr_set_take(opts, hp_of_str(hp_str_lit("cost")), hp_of_int(cost));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algo")), hp_of_str(hp_str_lit("2y")));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algoName")), hp_of_str(hp_str_lit("bcrypt")));
    } else if (strncmp(h->data, "$argon2id$", 10) == 0) {
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algo")), hp_of_str(hp_str_lit("argon2id")));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algoName")), hp_of_str(hp_str_lit("argon2id")));
    } else if (strncmp(h->data, "$argon2i$", 9) == 0) {
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algo")), hp_of_str(hp_str_lit("argon2i")));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algoName")), hp_of_str(hp_str_lit("argon2i")));
    } else {
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algo")), hp_null);
        hp_arr_set_take(m, hp_of_str(hp_str_lit("algoName")), hp_of_str(hp_str_lit("unknown")));
    }
    hp_arr_set_take(m, hp_of_str(hp_str_lit("options")), hp_of_arr(opts));
    return hp_of_arr(m);
}

hval hpbi_password_needs_rehash(hval hashv, hval algov, hval optsv) {
    (void)optsv;
    hval info = hpbi_password_get_info(hashv);
    hval a = hp_arr_get(info.u.a, hp_of_str(hp_str_lit("algo")));
    bool need = true;
    if (a.tag == HV_STR) {
        if (algov.tag == HV_STR && strcmp(a.u.s->data, algov.u.s->data) == 0) need = false;
        else if (algov.tag == HV_INT && strcmp(a.u.s->data, "hphp") == 0) need = false;
    }
    hp_val_rc_dec(info);
    RETB(need);
}

static hval hp_do_sscanf(const char *str, const char *fmt) {
    harr *out = hp_arr_new();
    const char *s = str, *f = fmt;
    while (*f) {
        if (isspace((unsigned char)*f)) {
            while (isspace((unsigned char)*f)) f++;
            while (isspace((unsigned char)*s)) s++;
            continue;
        }
        if (*f != '%') {
            if (*s != *f) break;
            s++; f++; continue;
        }
        f++;
        if (*f == '%') { if (*s != '%') break; s++; f++; continue; }
        int width = 0;
        while (isdigit((unsigned char)*f)) { width = width * 10 + (*f - '0'); f++; }
        if (*f == 'd' || *f == 'i' || *f == 'u' || *f == 'x' || *f == 'X' || *f == 'o') {
            int base = (*f == 'x' || *f == 'X') ? 16 : (*f == 'o' ? 8 : (*f == 'i' ? 0 : 10));
            while (isspace((unsigned char)*s)) s++;
            char *end = NULL;
            long long v = strtoll(s, &end, base);
            if (end == s) break;
            hp_arr_push_take(out, hp_of_int((int64_t)v));
            s = end; f++;
        } else if (*f == 'f' || *f == 'e' || *f == 'g') {
            while (isspace((unsigned char)*s)) s++;
            char *end = NULL;
            double v = strtod(s, &end);
            if (end == s) break;
            hp_arr_push_take(out, hp_of_float(v));
            s = end; f++;
        } else if (*f == 's') {
            while (isspace((unsigned char)*s)) s++;
            const char *st = s;
            int cnt = 0;
            while (*s && !isspace((unsigned char)*s) && (width == 0 || cnt < width)) { s++; cnt++; }
            if (s == st) break;
            hp_arr_push_take(out, hp_of_str(hp_str_new(st, (size_t)(s - st))));
            f++;
        } else if (*f == 'c') {
            int cnt = width > 0 ? width : 1;
            if (!*s) break;
            int got = 0;
            while (s[got] && got < cnt) got++;
            hp_arr_push_take(out, hp_of_str(hp_str_new(s, (size_t)got)));
            s += got; f++;
        } else break;
    }
    return hp_of_arr(out);
}

hval hpbi_sscanf(hval strv, hval fmtv) {
    return hp_do_sscanf(hp_std_as_str(strv)->data, hp_std_as_str(fmtv)->data);
}

hval hpbi_fscanf(hval hv, hval fmtv) {
    FILE *f = hp_file_lookup(hv, NULL);
    if (!f) RETB(false);
    char line[4096];
    if (!fgets(line, sizeof line, f)) RETB(false);
    return hp_do_sscanf(line, hp_std_as_str(fmtv)->data);
}

hval hpbi_vfprintf(hval hv, hval fmtv, hval argsv) {
    FILE *f = hp_file_lookup(hv, NULL);
    if (!f) RETB(false);
    hval sv = hpbi_sprintf(fmtv, argsv);
    if (sv.tag != HV_STR) RETI(0);
    size_t nw = fwrite(sv.u.s->data, 1, sv.u.s->len, f);
    hp_val_rc_dec(sv);
    RETI((int64_t)nw);
}

hval hpbi_fprintf(hval hv, hval fmtv, hval a0, hval a1, hval a2, hval a3, hval a4, hval a5) {
    harr *args = hp_arr_new();
    hval rest[6] = { a0, a1, a2, a3, a4, a5 };
    for (int i = 0; i < 6; i++) {
        if (rest[i].tag == HV_NULL) break;
        hp_val_rc_inc(rest[i]);
        hp_arr_push_take(args, rest[i]);
    }
    hval r = hpbi_vfprintf(hv, fmtv, hp_of_arr(args));
    hp_val_rc_dec(hp_of_arr(args));
    return r;
}

hval hpbi_call_user_func_array(hval cb, hval argsv) {
    if (cb.tag != HV_CLO) return hp_null;
    int nargs = 0;
    hval args[16];
    if (argsv.tag == HV_ARR) {
        nargs = (int)(argsv.u.a->len < 16 ? argsv.u.a->len : 16);
        for (int i = 0; i < nargs; i++) {
            args[i] = argsv.u.a->vals[i];
            hp_val_rc_inc(args[i]);
        }
    }
    return hp_closure_call(cb.u.p, nargs, args);
}

/* --- 10c. Shutdown / INI / Net / Syslog / Locale / Runtime --- */

static hval g_shutdown_fns[16];
static int g_shutdown_count = 0;
static bool g_shutdown_registered = false;
static bool g_shutdown_running = false;

static void hp_run_shutdown_fns(void) {
    if (g_shutdown_running) return;
    g_shutdown_running = true;
    for (int i = 0; i < g_shutdown_count; i++) {
        if (g_shutdown_fns[i].tag == HV_CLO) {
            hval r = hp_closure_call(g_shutdown_fns[i].u.p, 0, NULL);
            hp_val_rc_dec(r);
        }
    }
}

hval hpbi_register_shutdown_function(hval cb, hval arg0) {
    (void)arg0;
    if (!g_shutdown_registered) {
        atexit(hp_run_shutdown_fns);
        g_shutdown_registered = true;
    }
    if (g_shutdown_count < 16 && cb.tag == HV_CLO) {
        hp_val_rc_inc(cb);
        g_shutdown_fns[g_shutdown_count++] = cb;
    }
    return hp_null;
}

hval hpbi_ini_alter(hval kv, hval vv) { return hpbi_ini_set(kv, vv); }

hval hpbi_ini_get_all(hval extv, hval detailsv) {
    (void)extv;
    bool details = detailsv.tag == HV_NULL ? true : hp_val_to_bool(detailsv);
    harr *m = hp_arr_new();
    for (int i = 0; i < g_ini_count; i++) {
        if (details) {
            harr *e = hp_arr_new();
            hp_arr_set_take(e, hp_of_str(hp_str_lit("global_value")), hp_of_str(hp_str_cstr(g_ini_entries[i].orig)));
            hp_arr_set_take(e, hp_of_str(hp_str_lit("local_value")), hp_of_str(hp_str_cstr(g_ini_entries[i].val)));
            hp_arr_set_take(e, hp_of_str(hp_str_lit("access")), hp_of_int(7));
            hp_arr_set_take(m, hp_of_str(hp_str_cstr(g_ini_entries[i].key)), hp_of_arr(e));
        } else {
            hp_arr_set_take(m, hp_of_str(hp_str_cstr(g_ini_entries[i].key)), hp_of_str(hp_str_cstr(g_ini_entries[i].val)));
        }
    }
    return hp_of_arr(m);
}

hval hpbi_set_include_path(hval pathv) {
    hval kv = hp_of_str(hp_str_lit("include_path"));
    hval r = hpbi_ini_set(kv, pathv);
    hp_val_rc_dec(kv);
    return r;
}

hval hpbi_get_include_path(void) {
    HpIniEntry *e = hp_ini_find("include_path");
    RETS(hp_str_cstr(e ? e->val : "."));
}

hval hpbi_gethostbyname(hval hostv) {
    hstr *h = hp_std_as_str(hostv);
#if !defined(_WIN32)
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    if (getaddrinfo(h->data, NULL, &hints, &res) == 0 && res) {
        struct sockaddr_in *in = (struct sockaddr_in *)res->ai_addr;
        char ip[64]; inet_ntop(AF_INET, &in->sin_addr, ip, sizeof ip);
        freeaddrinfo(res);
        RETS(hp_str_cstr(ip));
    }
#endif
    RETS(hp_str_copy(h));
}

hval hpbi_gethostbynamel(hval hostv) {
    hstr *h = hp_std_as_str(hostv);
#if !defined(_WIN32)
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(h->data, NULL, &hints, &res) != 0 || !res) RETB(false);
    harr *a = hp_arr_new();
    for (struct addrinfo *p = res; p; p = p->ai_next) {
        struct sockaddr_in *in = (struct sockaddr_in *)p->ai_addr;
        char ip[64]; inet_ntop(AF_INET, &in->sin_addr, ip, sizeof ip);
        hp_arr_push_take(a, hp_of_str(hp_str_cstr(ip)));
    }
    freeaddrinfo(res);
    return hp_of_arr(a);
#else
    (void)h; RETB(false);
#endif
}

hval hpbi_gethostbyaddr(hval ipv) {
    hstr *ip = hp_std_as_str(ipv);
#if !defined(_WIN32)
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    if (inet_pton(AF_INET, ip->data, &sa.sin_addr) == 1) {
        char host[256];
        if (getnameinfo((struct sockaddr *)&sa, sizeof sa, host, sizeof host, NULL, 0, 0) == 0)
            RETS(hp_str_cstr(host));
    }
#endif
    RETS(hp_str_copy(ip));
}

hval hpbi_getservbyname(hval svc, hval proto) {
#if !defined(_WIN32)
    struct servent *se = getservbyname(hp_std_as_str(svc)->data, hp_std_as_str(proto)->data);
    if (!se) RETB(false);
    RETI(ntohs((uint16_t)se->s_port));
#else
    (void)svc; (void)proto; RETB(false);
#endif
}

hval hpbi_getservbyport(hval port, hval proto) {
#if !defined(_WIN32)
    struct servent *se = getservbyport(htons((uint16_t)hp_val_to_int(port)), hp_std_as_str(proto)->data);
    if (!se) RETB(false);
    RETS(hp_str_cstr(se->s_name));
#else
    (void)port; (void)proto; RETB(false);
#endif
}

hval hpbi_getprotobyname(hval name) {
#if !defined(_WIN32)
    struct protoent *pe = getprotobyname(hp_std_as_str(name)->data);
    if (!pe) RETB(false);
    RETI(pe->p_proto);
#else
    (void)name; RETB(false);
#endif
}

hval hpbi_getprotobynumber(hval num) {
#if !defined(_WIN32)
    struct protoent *pe = getprotobynumber((int)hp_val_to_int(num));
    if (!pe) RETB(false);
    RETS(hp_str_cstr(pe->p_name));
#else
    (void)num; RETB(false);
#endif
}

hval hpbi_openlog(hval pref, hval flags, hval fac) {
#if !defined(_WIN32)
    openlog(hp_std_as_str(pref)->data, (int)hp_val_to_int(flags), (int)hp_val_to_int(fac));
#else
    (void)pref; (void)flags; (void)fac;
#endif
    RETB(true);
}

hval hpbi_closelog(void) {
#if !defined(_WIN32)
    closelog();
#endif
    RETB(true);
}

hval hpbi_syslog(hval prio, hval msg) {
#if !defined(_WIN32)
    syslog((int)hp_val_to_int(prio), "%s", hp_std_as_str(msg)->data);
#else
    (void)prio; (void)msg;
#endif
    RETB(true);
}

hval hpbi_setlocale(hval cat, hval loc) {
#if !defined(_WIN32)
    const char *ls = (loc.tag == HV_INT && loc.u.i == 0) ? NULL : hp_std_as_str(loc)->data;
    const char *r = setlocale((int)hp_val_to_int(cat), ls);
    if (!r) RETB(false);
    RETS(hp_str_cstr(r));
#else
    (void)cat; (void)loc; RETS(hp_str_lit("C"));
#endif
}

hval hpbi_localeconv(void) {
    struct lconv *lc = localeconv();
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("decimal_point")), hp_of_str(hp_str_cstr(lc->decimal_point ? lc->decimal_point : ".")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("thousands_sep")), hp_of_str(hp_str_cstr(lc->thousands_sep ? lc->thousands_sep : "")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("currency_symbol")), hp_of_str(hp_str_cstr(lc->currency_symbol ? lc->currency_symbol : "")));
    return hp_of_arr(m);
}

hval hpbi_getrusage(hval who) {
#if !defined(_WIN32)
    struct rusage ru;
    if (getrusage(who.tag != HV_NULL && hp_val_to_int(who) == 1 ? RUSAGE_CHILDREN : RUSAGE_SELF, &ru) != 0)
        RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("ru_utime.tv_sec")), hp_of_int((int64_t)ru.ru_utime.tv_sec));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("ru_utime.tv_usec")), hp_of_int((int64_t)ru.ru_utime.tv_usec));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("ru_stime.tv_sec")), hp_of_int((int64_t)ru.ru_stime.tv_sec));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("ru_stime.tv_usec")), hp_of_int((int64_t)ru.ru_stime.tv_usec));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("ru_maxrss")), hp_of_int((int64_t)ru.ru_maxrss));
    return hp_of_arr(m);
#else
    (void)who; RETB(false);
#endif
}

hval hpbi_ftok(hval path, hval proj) {
#if !defined(_WIN32)
    hstr *pr = hp_std_as_str(proj);
    key_t k = ftok(hp_std_as_str(path)->data, pr->len > 0 ? (int)(unsigned char)pr->data[0] : 0);
    RETI((int64_t)k);
#else
    (void)path; (void)proj; RETI(-1);
#endif
}

hval hpbi_get_current_user(void) {
#if !defined(_WIN32)
    struct passwd *pw = getpwuid(getuid());
    RETS(hp_str_cstr(pw && pw->pw_name ? pw->pw_name : ""));
#else
    const char *u = getenv("USERNAME");
    RETS(hp_str_cstr(u ? u : ""));
#endif
}

hval hpbi_getmyinode(void) { RETB(false); }
hval hpbi_getlastmod(void) { RETB(false); }

hval hpbi_time_nanosleep(hval secv, hval nanov) {
#if !defined(_WIN32)
    struct timespec req, rem;
    req.tv_sec = (time_t)hp_val_to_int(secv);
    req.tv_nsec = (long)hp_val_to_int(nanov);
    if (nanosleep(&req, &rem) == 0) RETB(true);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("seconds")), hp_of_int((int64_t)rem.tv_sec));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("nanoseconds")), hp_of_int((int64_t)rem.tv_nsec));
    return hp_of_arr(m);
#else
    (void)secv; (void)nanov; RETB(true);
#endif
}

hval hpbi_time_sleep_until(hval tsv) {
    double target = hp_val_to_float(tsv);
    struct timespec ts;
#if !defined(_WIN32)
    clock_gettime(CLOCK_REALTIME, &ts);
    double now = (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
    double diff = target - now;
    if (diff > 0) {
        struct timespec req;
        req.tv_sec = (time_t)diff;
        req.tv_nsec = (long)((diff - (double)req.tv_sec) * 1e9);
        nanosleep(&req, NULL);
    }
#else
    (void)target; (void)ts;
#endif
    RETB(true);
}

static _Thread_local char g_proc_title[256] = "hphp";
static _Thread_local int g_ignore_user_abort = 0;

hval hpbi_set_time_limit(hval secv) { (void)secv; RETB(true); }
hval hpbi_memory_reset_peak_usage(void) { return hp_null; }
hval hpbi_cli_set_process_title(hval tv) {
    snprintf(g_proc_title, sizeof g_proc_title, "%s", hp_std_as_str(tv)->data);
    RETB(true);
}
hval hpbi_cli_get_process_title(void) { RETS(hp_str_cstr(g_proc_title)); }
hval hpbi_connection_aborted(void) { RETI(0); }
hval hpbi_connection_status(void) { RETI(0); }
hval hpbi_ignore_user_abort(hval val) {
    int prev = g_ignore_user_abort;
    if (val.tag != HV_NULL) g_ignore_user_abort = hp_val_to_bool(val) ? 1 : 0;
    RETI(prev);
}
hval hpbi_realpath_cache_get(void) { return hp_of_arr(hp_arr_new()); }
hval hpbi_realpath_cache_size(void) { RETI(0); }
hval hpbi_phpinfo(hval whatv) {
    (void)whatv;
    const char *info = "HolyPHP Native Runtime (Stock PHP Stdlib M3)\n";
    hp_stdout_write(info, strlen(info));
    RETB(true);
}
hval hpbi_phpcredits(hval flagsv) { (void)flagsv; RETB(true); }
hval hpbi_php_ini_loaded_file(void) { RETB(false); }
hval hpbi_php_ini_scanned_files(void) { RETB(false); }
hval hpbi_get_cfg_var(hval keyv) { (void)keyv; RETB(false); }
hval hpbi_proc_nice(hval priov) {
#if !defined(_WIN32)
    RETB(nice((int)hp_val_to_int(priov)) != -1 || errno == 0);
#else
    (void)priov; RETB(false);
#endif
}
hval hpbi_proc_terminate(hval pv, hval sigv) {
    (void)pv; (void)sigv;
    RETB(false);
}

hval hpbi_chown(hval pathv, hval userv) {
#if !defined(_WIN32)
    uid_t uid = (uid_t)-1;
    if (userv.tag == HV_INT) uid = (uid_t)userv.u.i;
    else {
        struct passwd *pw = getpwnam(hp_std_as_str(userv)->data);
        if (!pw) RETB(false);
        uid = pw->pw_uid;
    }
    RETB(chown(hp_std_as_str(pathv)->data, uid, (gid_t)-1) == 0);
#else
    (void)pathv; (void)userv; RETB(false);
#endif
}

hval hpbi_chgrp(hval pathv, hval grpv) {
#if !defined(_WIN32)
    gid_t gid = (gid_t)-1;
    if (grpv.tag == HV_INT) gid = (gid_t)grpv.u.i;
    else {
        struct group *gr = getgrnam(hp_std_as_str(grpv)->data);
        if (!gr) RETB(false);
        gid = gr->gr_gid;
    }
    RETB(chown(hp_std_as_str(pathv)->data, (uid_t)-1, gid) == 0);
#else
    (void)pathv; (void)grpv; RETB(false);
#endif
}

hval hpbi_lchown(hval pathv, hval userv) {
#if !defined(_WIN32)
    uid_t uid = (uid_t)-1;
    if (userv.tag == HV_INT) uid = (uid_t)userv.u.i;
    else {
        struct passwd *pw = getpwnam(hp_std_as_str(userv)->data);
        if (!pw) RETB(false);
        uid = pw->pw_uid;
    }
    RETB(lchown(hp_std_as_str(pathv)->data, uid, (gid_t)-1) == 0);
#else
    (void)pathv; (void)userv; RETB(false);
#endif
}

hval hpbi_lchgrp(hval pathv, hval grpv) {
#if !defined(_WIN32)
    gid_t gid = (gid_t)-1;
    if (grpv.tag == HV_INT) gid = (gid_t)grpv.u.i;
    else {
        struct group *gr = getgrnam(hp_std_as_str(grpv)->data);
        if (!gr) RETB(false);
        gid = gr->gr_gid;
    }
    RETB(lchown(hp_std_as_str(pathv)->data, (uid_t)-1, gid) == 0);
#else
    (void)pathv; (void)grpv; RETB(false);
#endif
}

hval hpbi_linkinfo(hval pathv) {
#if !defined(_WIN32)
    struct stat st;
    if (lstat(hp_std_as_str(pathv)->data, &st) != 0) RETI(-1);
    RETI((int64_t)st.st_dev);
#else
    (void)pathv; RETI(-1);
#endif
}

hval hpbi_dir(hval pathv, hval ctxv) {
    (void)ctxv;
    hval h = hpbi_opendir(pathv);
    if (h.tag != HV_INT) RETB(false);
    harr *m = hp_arr_new();
    hp_val_rc_inc(pathv);
    hp_arr_set_take(m, hp_of_str(hp_str_lit("path")), pathv);
    hp_arr_set_take(m, hp_of_str(hp_str_lit("handle")), h);
    return hp_of_arr(m);
}

hval hpbi_getopt(hval shortv, hval longv, hval restv) {
    (void)restv;
    extern harr *hp_saved_argv;
    hstr *sh = hp_std_as_str(shortv);
    harr *res = hp_arr_new();
    if (!hp_saved_argv) return hp_of_arr(res);
    for (int i = 1; i < (int)hp_saved_argv->len; i++) {
        hstr *a = hp_std_as_str(hp_saved_argv->vals[i]);
        if (a->len >= 3 && a->data[0] == '-' && a->data[1] == '-' && longv.tag == HV_ARR) {
            const char *nm = a->data + 2;
            const char *eq = strchr(nm, '=');
            size_t nlen = eq ? (size_t)(eq - nm) : strlen(nm);
            for (size_t j = 0; j < longv.u.a->len; j++) {
                hstr *spec = hp_std_as_str(longv.u.a->vals[j]);
                size_t slen = spec->len;
                bool req = false;
                if (slen > 0 && spec->data[slen - 1] == ':') { req = true; slen--; }
                if (slen > 0 && spec->data[slen - 1] == ':') slen--;
                if (slen == nlen && memcmp(spec->data, nm, nlen) == 0) {
                    if (eq) hp_arr_set_take(res, hp_of_str(hp_str_new(nm, nlen)), hp_of_str(hp_str_cstr(eq + 1)));
                    else if (req && i + 1 < (int)hp_saved_argv->len)
                        hp_arr_set_take(res, hp_of_str(hp_str_new(nm, nlen)), hp_of_str(hp_str_copy(hp_std_as_str(hp_saved_argv->vals[++i]))));
                    else hp_arr_set_take(res, hp_of_str(hp_str_new(nm, nlen)), hp_of_bool(false));
                    break;
                }
            }
        } else if (a->len >= 2 && a->data[0] == '-' && a->data[1] != '-') {
            char opt = a->data[1];
            const char *p = strchr(sh->data, opt);
            if (p) {
                char key[2] = { opt, 0 };
                if (p[1] == ':' && p[2] != ':') {
                    if (a->len > 2) hp_arr_set_take(res, hp_of_str(hp_str_cstr(key)), hp_of_str(hp_str_cstr(a->data + 2)));
                    else if (i + 1 < (int)hp_saved_argv->len)
                        hp_arr_set_take(res, hp_of_str(hp_str_cstr(key)), hp_of_str(hp_str_copy(hp_std_as_str(hp_saved_argv->vals[++i]))));
                } else hp_arr_set_take(res, hp_of_str(hp_str_cstr(key)), hp_of_bool(false));
            }
        }
    }
    return hp_of_arr(res);
}
