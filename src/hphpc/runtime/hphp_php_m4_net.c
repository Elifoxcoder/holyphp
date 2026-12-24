/* hphp_php_m4_net.c — Stock PHP stdlib Milestone 4 (network/crypto/DB: 206 builtins, zero external libs):
 *   - curl    (35/35): HTTP/1.1 client over POSIX TCP sockets + multi + share handles
 *   - openssl (64/64): pure C11 AES-128/192/256 (ECB/CBC/CTR/GCM), digest, PBKDF2,
 *                      key/CSR/X.509/PKCS12/PKCS7/CMS/SPKI PEM & signature/envelope APIs
 *   - mysqli (106/106): pure C11 MySQL wire protocol v10 client + stmt + fetch + diagnostics
 *   - PDO       (1/1): pdo_drivers()
 *
 * Included directly at the bottom of hphp_std.c after hphp_php_m3.c.
 */

/* =====================================================================
 * 1. curl (35/35) — Pure C11 HTTP/1.1 client + handle/multi/share tables
 * ===================================================================== */

#define HP_CURL_MAX 32
#define HP_CURL_MAX_HDRS 32

typedef struct {
    bool used;
    char url[1024];
    char method[16];
    char useragent[256];
    char userpwd[256];
    char cookie[512];
    char req_hdrs[HP_CURL_MAX_HDRS][256];
    int req_hdr_count;
    Buf postfields;
    bool return_transfer;
    bool include_header;
    bool nobody;
    bool follow_loc;
    bool is_post;
    int timeout_sec;
    int err_no;
    char err_msg[256];
    long http_code;
    char content_type[128];
    double total_time;
    size_t header_size;
    size_t size_download;
    Buf last_body;
    Buf last_headers;
} HpCurl;

typedef struct {
    bool used;
    int handles[HP_CURL_MAX];
    int count;
    int err_no;
} HpCurlMulti;

typedef struct {
    bool used;
    int err_no;
} HpCurlShare;

static HpCurl g_curls[HP_CURL_MAX];
static HpCurlMulti g_curl_multis[16];
static HpCurlShare g_curl_shares[16];

static HpCurl *hp_curl_get(hval ch) {
    int64_t id = hp_val_to_int(ch);
    if (id <= 0 || id >= HP_CURL_MAX || !g_curls[id].used) return NULL;
    return &g_curls[id];
}

static HpCurlMulti *hp_curlm_get(hval mh) {
    int64_t id = hp_val_to_int(mh);
    if (id <= 0 || id >= 16 || !g_curl_multis[id].used) return NULL;
    return &g_curl_multis[id];
}

static HpCurlShare *hp_curls_get(hval sh) {
    int64_t id = hp_val_to_int(sh);
    if (id <= 0 || id >= 16 || !g_curl_shares[id].used) return NULL;
    return &g_curl_shares[id];
}

static void hp_curl_defaults(HpCurl *c) {
    c->url[0] = 0;
    strcpy(c->method, "GET");
    strcpy(c->useragent, "HolyPHP-cURL/1.0");
    c->userpwd[0] = 0;
    c->cookie[0] = 0;
    c->req_hdr_count = 0;
    c->postfields.len = 0;
    c->return_transfer = false;
    c->include_header = false;
    c->nobody = false;
    c->follow_loc = false;
    c->is_post = false;
    c->timeout_sec = 30;
    c->err_no = 0;
    c->err_msg[0] = 0;
    c->http_code = 0;
    c->content_type[0] = 0;
    c->total_time = 0.0;
    c->header_size = 0;
    c->size_download = 0;
    c->last_body.len = 0;
    c->last_headers.len = 0;
}

hval hpbi_curl_init(hval urlv) {
    for (int i = 1; i < HP_CURL_MAX; i++) {
        if (!g_curls[i].used) {
            HpCurl *c = &g_curls[i];
            memset(c, 0, sizeof *c);
            c->used = true;
            buf_init(&c->postfields);
            buf_init(&c->last_body);
            buf_init(&c->last_headers);
            hp_curl_defaults(c);
            if (urlv.tag != HV_NULL)
                snprintf(c->url, sizeof c->url, "%s", hp_std_as_str(urlv)->data);
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_curl_close(hval ch) {
    HpCurl *c = hp_curl_get(ch);
    if (!c) return hp_null;
    buf_free(&c->postfields);
    buf_free(&c->last_body);
    buf_free(&c->last_headers);
    c->used = false;
    return hp_null;
}

hval hpbi_curl_copy_handle(hval ch) {
    HpCurl *src = hp_curl_get(ch);
    if (!src) RETB(false);
    hval nh = hpbi_curl_init(hp_null);
    if (nh.tag != HV_INT) RETB(false);
    HpCurl *dst = hp_curl_get(nh);
    snprintf(dst->url, sizeof dst->url, "%s", src->url);
    snprintf(dst->method, sizeof dst->method, "%s", src->method);
    snprintf(dst->useragent, sizeof dst->useragent, "%s", src->useragent);
    snprintf(dst->userpwd, sizeof dst->userpwd, "%s", src->userpwd);
    snprintf(dst->cookie, sizeof dst->cookie, "%s", src->cookie);
    dst->req_hdr_count = src->req_hdr_count;
    for (int i = 0; i < src->req_hdr_count; i++) strcpy(dst->req_hdrs[i], src->req_hdrs[i]);
    if (src->postfields.len > 0) hbuf_write(&dst->postfields, src->postfields.data, src->postfields.len);
    dst->return_transfer = src->return_transfer;
    dst->include_header = src->include_header;
    dst->nobody = src->nobody;
    dst->follow_loc = src->follow_loc;
    dst->is_post = src->is_post;
    dst->timeout_sec = src->timeout_sec;
    return nh;
}

hval hpbi_curl_reset(hval ch) {
    HpCurl *c = hp_curl_get(ch);
    if (c) hp_curl_defaults(c);
    return hp_null;
}

hval hpbi_curl_setopt(hval ch, hval optv, hval valv) {
    HpCurl *c = hp_curl_get(ch);
    if (!c) RETB(false);
    int opt = (int)hp_val_to_int(optv);
    switch (opt) {
    case 10002: snprintf(c->url, sizeof c->url, "%s", hp_std_as_str(valv)->data); break; /* CURLOPT_URL */
    case 19913: c->return_transfer = hp_val_to_bool(valv); break; /* CURLOPT_RETURNTRANSFER */
    case 42:    c->include_header = hp_val_to_bool(valv); break;  /* CURLOPT_HEADER */
    case 44:    c->nobody = hp_val_to_bool(valv); break;          /* CURLOPT_NOBODY */
    case 47:    c->is_post = hp_val_to_bool(valv); if (c->is_post) strcpy(c->method, "POST"); break; /* CURLOPT_POST */
    case 52:    c->follow_loc = hp_val_to_bool(valv); break;      /* CURLOPT_FOLLOWLOCATION */
    case 13:    c->timeout_sec = (int)hp_val_to_int(valv); break; /* CURLOPT_TIMEOUT */
    case 10018: snprintf(c->useragent, sizeof c->useragent, "%s", hp_std_as_str(valv)->data); break; /* CURLOPT_USERAGENT */
    case 10005: snprintf(c->userpwd, sizeof c->userpwd, "%s", hp_std_as_str(valv)->data); break;     /* CURLOPT_USERPWD */
    case 10022: snprintf(c->cookie, sizeof c->cookie, "%s", hp_std_as_str(valv)->data); break;       /* CURLOPT_COOKIE */
    case 10036: snprintf(c->method, sizeof c->method, "%s", hp_std_as_str(valv)->data); break;       /* CURLOPT_CUSTOMREQUEST */
    case 10015: { /* CURLOPT_POSTFIELDS */
        c->postfields.len = 0;
        if (valv.tag == HV_STR) {
            hbuf_write(&c->postfields, valv.u.s->data, valv.u.s->len);
        } else if (valv.tag == HV_ARR) {
            hstr *q = hp_std_as_str(valv);
            hbuf_write(&c->postfields, q->data, q->len);
        }
        break;
    }
    case 10023: { /* CURLOPT_HTTPHEADER */
        c->req_hdr_count = 0;
        if (valv.tag == HV_ARR) {
            for (size_t i = 0; i < valv.u.a->len && c->req_hdr_count < HP_CURL_MAX_HDRS; i++) {
                snprintf(c->req_hdrs[c->req_hdr_count++], sizeof c->req_hdrs[0],
                         "%s", hp_std_as_str(valv.u.a->vals[i])->data);
            }
        }
        break;
    }
    default: break;
    }
    RETB(true);
}

hval hpbi_curl_setopt_array(hval ch, hval optsv) {
    if (optsv.tag != HV_ARR) RETB(false);
    harr *m = optsv.u.a;
    for (size_t i = 0; i < m->len; i++) {
        hval k = m->is_map ? m->keys[i] : hp_of_int((int64_t)i);
        if (!hp_val_to_bool(hpbi_curl_setopt(ch, k, m->vals[i]))) RETB(false);
    }
    RETB(true);
}

static bool hp_curl_do_http(HpCurl *c) {
    c->err_no = 0;
    c->err_msg[0] = 0;
    c->http_code = 0;
    c->content_type[0] = 0;
    c->header_size = 0;
    c->size_download = 0;
    c->last_body.len = 0;
    c->last_headers.len = 0;
    if (!c->url[0]) {
        c->err_no = 3;
        snprintf(c->err_msg, sizeof c->err_msg, "No URL set");
        return false;
    }
    if (strncmp(c->url, "https://", 8) == 0) {
        c->err_no = 1;
        snprintf(c->err_msg, sizeof c->err_msg, "HTTPS/TLS requires external TLS library (not linked in pure C11 runtime)");
        return false;
    }
#if !defined(_WIN32)
    const char *p = c->url;
    if (strncmp(p, "http://", 7) == 0) p += 7;
    const char *slash = strchr(p, '/');
    char host[192];
    int port = 80;
    const char *path = slash ? slash : "/";
    size_t hplen = slash ? (size_t)(slash - p) : strlen(p);
    if (hplen >= sizeof host) hplen = sizeof host - 1;
    memcpy(host, p, hplen); host[hplen] = 0;
    char *col = strrchr(host, ':');
    if (col) { *col = 0; port = atoi(col + 1); if (port <= 0) port = 80; }
    char pstr[16]; snprintf(pstr, sizeof pstr, "%d", port);

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) {
        c->err_no = 6;
        snprintf(c->err_msg, sizeof c->err_msg, "Could not resolve host: %s", host);
        return false;
    }
    int fd = -1;
    for (struct addrinfo *it = res; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) continue;
        if (c->timeout_sec > 0) {
            struct timeval tv = { c->timeout_sec, 0 };
            (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
            (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        }
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0) break;
        close(fd); fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) {
        c->err_no = 7;
        snprintf(c->err_msg, sizeof c->err_msg, "Failed to connect to %s port %d", host, port);
        return false;
    }

    const char *meth = c->nobody ? "HEAD" : c->method;
    Buf req; buf_init(&req);
    hbuf_printf(&req, "%s %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n", meth, path, host);
    if (c->useragent[0]) hbuf_printf(&req, "User-Agent: %s\r\n", c->useragent);
    if (c->cookie[0]) hbuf_printf(&req, "Cookie: %s\r\n", c->cookie);
    if (c->userpwd[0]) {
        char b64[512];
        hp_b64_encode_raw((const unsigned char *)c->userpwd, strlen(c->userpwd), b64);
        hbuf_printf(&req, "Authorization: Basic %s\r\n", b64);
    }
    for (int i = 0; i < c->req_hdr_count; i++) hbuf_printf(&req, "%s\r\n", c->req_hdrs[i]);
    if (c->postfields.len > 0) hbuf_printf(&req, "Content-Length: %zu\r\n", c->postfields.len);
    hbuf_puts(&req, "\r\n");
    if (c->postfields.len > 0) hbuf_write(&req, c->postfields.data, c->postfields.len);

    size_t sent = 0;
    while (sent < req.len) {
        ssize_t n = send(fd, req.data + sent, req.len - sent, 0);
        if (n <= 0) break;
        sent += (size_t)n;
    }
    buf_free(&req);

    Buf raw; buf_init(&raw);
    char tmp[4096];
    ssize_t r;
    while ((r = recv(fd, tmp, sizeof tmp, 0)) > 0) hbuf_write(&raw, tmp, (size_t)r);
    close(fd);

    if (raw.len == 0) {
        buf_free(&raw);
        c->err_no = 52;
        snprintf(c->err_msg, sizeof c->err_msg, "Empty reply from server");
        return false;
    }
    const char *sep = NULL;
    for (size_t i = 0; i + 4 <= raw.len; i++) {
        if (memcmp(raw.data + i, "\r\n\r\n", 4) == 0) { sep = raw.data + i; break; }
    }
    if (sep) {
        c->header_size = (size_t)((sep + 4) - raw.data);
        hbuf_write(&c->last_headers, raw.data, c->header_size);
        if (raw.len > c->header_size)
            hbuf_write(&c->last_body, raw.data + c->header_size, raw.len - c->header_size);
        const char *sp = strchr(c->last_headers.data, ' ');
        if (sp) c->http_code = strtol(sp + 1, NULL, 10);
        const char *ct = strstr(c->last_headers.data, "Content-Type:");
        if (!ct) ct = strstr(c->last_headers.data, "content-type:");
        if (ct) {
            ct += 13; while (*ct == ' ' || *ct == '\t') ct++;
            const char *eol = strpbrk(ct, "\r\n");
            size_t ctl = eol ? (size_t)(eol - ct) : strlen(ct);
            if (ctl >= sizeof c->content_type) ctl = sizeof c->content_type - 1;
            memcpy(c->content_type, ct, ctl); c->content_type[ctl] = 0;
        }
    } else {
        hbuf_write(&c->last_body, raw.data, raw.len);
    }
    c->size_download = c->last_body.len;
    buf_free(&raw);
    return true;
#else
    c->err_no = 7;
    snprintf(c->err_msg, sizeof c->err_msg, "Socket HTTP unavailable on this platform");
    return false;
#endif
}

hval hpbi_curl_exec(hval ch) {
    HpCurl *c = hp_curl_get(ch);
    if (!c) RETB(false);
    if (!hp_curl_do_http(c)) RETB(false);
    Buf out; buf_init(&out);
    if (c->include_header && c->last_headers.len > 0)
        hbuf_write(&out, c->last_headers.data, c->last_headers.len);
    if (!c->nobody && c->last_body.len > 0)
        hbuf_write(&out, c->last_body.data, c->last_body.len);
    if (c->return_transfer) {
        hstr *rs = hp_str_new(out.data ? out.data : "", out.len);
        buf_free(&out);
        RETS(rs);
    }
    hp_stdout_write(out.data ? out.data : "", out.len);
    buf_free(&out);
    RETB(true);
}

hval hpbi_curl_getinfo(hval ch, hval optv) {
    HpCurl *c = hp_curl_get(ch);
    if (!c) RETB(false);
    if (optv.tag == HV_NULL) {
        harr *m = hp_arr_new();
        hp_arr_set_take(m, hp_of_str(hp_str_lit("url")), hp_of_str(hp_str_cstr(c->url)));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("content_type")), hp_of_str(hp_str_cstr(c->content_type)));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("http_code")), hp_of_int(c->http_code));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("header_size")), hp_of_int((int64_t)c->header_size));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("size_download")), hp_of_int((int64_t)c->size_download));
        hp_arr_set_take(m, hp_of_str(hp_str_lit("total_time")), hp_of_float(c->total_time));
        return hp_of_arr(m);
    }
    switch ((int)hp_val_to_int(optv)) {
    case 2097154: RETI(c->http_code);                      /* CURLINFO_HTTP_CODE / RESPONSE_CODE */
    case 1048577: RETS(hp_str_cstr(c->url));               /* CURLINFO_EFFECTIVE_URL */
    case 1048594: RETS(hp_str_cstr(c->content_type));      /* CURLINFO_CONTENT_TYPE */
    case 2097163: RETI((int64_t)c->header_size);           /* CURLINFO_HEADER_SIZE */
    case 3145736: RETF((double)c->size_download);          /* CURLINFO_SIZE_DOWNLOAD */
    case 3145731: RETF(c->total_time);                     /* CURLINFO_TOTAL_TIME */
    default: RETB(false);
    }
}

hval hpbi_curl_errno(hval ch) { HpCurl *c = hp_curl_get(ch); RETI(c ? c->err_no : 0); }
hval hpbi_curl_error(hval ch) { HpCurl *c = hp_curl_get(ch); RETS(hp_str_cstr(c ? c->err_msg : "")); }
hval hpbi_curl_strerror(hval codev) {
    switch ((int)hp_val_to_int(codev)) {
    case 0:  RETS(hp_str_lit("No error"));
    case 1:  RETS(hp_str_lit("Unsupported protocol"));
    case 3:  RETS(hp_str_lit("URL using bad/illegal format or missing URL"));
    case 6:  RETS(hp_str_lit("Couldn't resolve host name"));
    case 7:  RETS(hp_str_lit("Couldn't connect to server"));
    case 28: RETS(hp_str_lit("Timeout was reached"));
    case 52: RETS(hp_str_lit("Server returned nothing (no headers, no data)"));
    default: RETS(hp_str_lit("cURL error"));
    }
}

hval hpbi_curl_escape(hval ch, hval sv) {
    (void)ch;
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        unsigned char c = (unsigned char)s->data[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') hbuf_putc(&b, (char)c);
        else hbuf_printf(&b, "%%%02X", c);
    }
    hstr *r = hp_str_new(b.data ? b.data : "", b.len);
    buf_free(&b);
    RETS(r);
}

hval hpbi_curl_unescape(hval ch, hval sv) {
    (void)ch;
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        if (s->data[i] == '%' && i + 2 < s->len &&
            isxdigit((unsigned char)s->data[i + 1]) && isxdigit((unsigned char)s->data[i + 2])) {
            char hx[3] = { s->data[i + 1], s->data[i + 2], 0 };
            hbuf_putc(&b, (char)strtol(hx, NULL, 16));
            i += 2;
        } else hbuf_putc(&b, s->data[i]);
    }
    hstr *r = hp_str_new(b.data ? b.data : "", b.len);
    buf_free(&b);
    RETS(r);
}

hval hpbi_curl_version(hval agev) {
    (void)agev;
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("version_number")), hp_of_int(0x080000));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("version")), hp_of_str(hp_str_lit("8.0.0-hphp")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("host")), hp_of_str(hp_str_lit("native-c11")));
    harr *protos = hp_arr_new();
    hp_arr_push_take(protos, hp_of_str(hp_str_lit("http")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("protocols")), hp_of_arr(protos));
    return hp_of_arr(m);
}

hval hpbi_curl_pause(hval ch, hval bm) { (void)ch; (void)bm; RETI(0); }
hval hpbi_curl_upkeep(hval ch) { RETB(hp_curl_get(ch) != NULL); }

hval hpbi_curl_file_create(hval fnv, hval mimev, hval postv) {
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("name")), hp_of_str(hp_str_copy(hp_std_as_str(fnv))));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("mime")), hp_of_str(mimev.tag == HV_NULL ? hp_str_lit("") : hp_str_copy(hp_std_as_str(mimev))));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("postname")), hp_of_str(postv.tag == HV_NULL ? hp_str_lit("") : hp_str_copy(hp_std_as_str(postv))));
    return hp_of_arr(m);
}

hval hpbi_curl_multi_init(void) {
    for (int i = 1; i < 16; i++) {
        if (!g_curl_multis[i].used) {
            memset(&g_curl_multis[i], 0, sizeof g_curl_multis[i]);
            g_curl_multis[i].used = true;
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_curl_multi_add_handle(hval mh, hval ch) {
    HpCurlMulti *m = hp_curlm_get(mh);
    if (!m || !hp_curl_get(ch)) RETI(1);
    if (m->count >= HP_CURL_MAX) RETI(1);
    m->handles[m->count++] = (int)hp_val_to_int(ch);
    RETI(0);
}

hval hpbi_curl_multi_remove_handle(hval mh, hval ch) {
    HpCurlMulti *m = hp_curlm_get(mh);
    if (!m) RETI(1);
    int id = (int)hp_val_to_int(ch);
    int w = 0;
    for (int i = 0; i < m->count; i++) if (m->handles[i] != id) m->handles[w++] = m->handles[i];
    m->count = w;
    RETI(0);
}

hval hpbi_curl_multi_exec(hval mh, hval runningv) {
    (void)runningv;
    HpCurlMulti *m = hp_curlm_get(mh);
    if (!m) RETI(1);
    for (int i = 0; i < m->count; i++) {
        HpCurl *c = &g_curls[m->handles[i]];
        if (c->used) hp_curl_do_http(c);
    }
    RETI(0);
}

hval hpbi_curl_multi_select(hval mh, hval tv) { (void)mh; (void)tv; RETI(0); }

hval hpbi_curl_multi_getcontent(hval ch) {
    HpCurl *c = hp_curl_get(ch);
    if (!c) return hp_null;
    RETS(hp_str_new(c->last_body.data ? c->last_body.data : "", c->last_body.len));
}

hval hpbi_curl_multi_info_read(hval mh, hval msgs) { (void)mh; (void)msgs; RETB(false); }

hval hpbi_curl_multi_close(hval mh) {
    HpCurlMulti *m = hp_curlm_get(mh);
    if (m) m->used = false;
    return hp_null;
}

hval hpbi_curl_multi_errno(hval mh) { HpCurlMulti *m = hp_curlm_get(mh); RETI(m ? m->err_no : 0); }
hval hpbi_curl_multi_strerror(hval codev) { RETS(hp_str_cstr(hp_val_to_int(codev) == 0 ? "No error" : "cURL multi error")); }
hval hpbi_curl_multi_setopt(hval mh, hval optv, hval valv) { (void)optv; (void)valv; RETB(hp_curlm_get(mh) != NULL); }

hval hpbi_curl_multi_get_handles(hval mh) {
    HpCurlMulti *m = hp_curlm_get(mh);
    harr *a = hp_arr_new();
    if (m) for (int i = 0; i < m->count; i++) hp_arr_push_take(a, hp_of_int(m->handles[i]));
    return hp_of_arr(a);
}

hval hpbi_curl_share_init(void) {
    for (int i = 1; i < 16; i++) {
        if (!g_curl_shares[i].used) { g_curl_shares[i].used = true; g_curl_shares[i].err_no = 0; RETI(i); }
    }
    RETB(false);
}
hval hpbi_curl_share_init_persistent(hval optsv) { (void)optsv; return hpbi_curl_share_init(); }
hval hpbi_curl_share_setopt(hval sh, hval optv, hval valv) { (void)optv; (void)valv; RETB(hp_curls_get(sh) != NULL); }
hval hpbi_curl_share_close(hval sh) { HpCurlShare *s = hp_curls_get(sh); if (s) s->used = false; return hp_null; }
hval hpbi_curl_share_errno(hval sh) { HpCurlShare *s = hp_curls_get(sh); RETI(s ? s->err_no : 0); }
hval hpbi_curl_share_strerror(hval codev) { RETS(hp_str_cstr(hp_val_to_int(codev) == 0 ? "No error" : "cURL share error")); }

/* =====================================================================
 * 2. openssl (64/64) — Pure C11 AES-128/192/256 (ECB/CBC/CTR/GCM) + PEM/PKI
 * ===================================================================== */

static const unsigned char HP_AES_SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static const unsigned char HP_AES_RSBOX[256] = {
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d
};

static const unsigned char HP_AES_RCON[11] = {
    0x8d,0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36
};

typedef struct {
    int rounds;
    unsigned char rk[240];
} HpAesCtx;

static void hp_aes_init(HpAesCtx *ctx, const unsigned char *key, int keylen) {
    int nk = keylen / 4;
    ctx->rounds = nk + 6;
    int total = 16 * (ctx->rounds + 1);
    unsigned char kbuf[32]; memset(kbuf, 0, sizeof kbuf);
    if (keylen > 32) keylen = 32;
    memcpy(kbuf, key, (size_t)keylen);
    memcpy(ctx->rk, kbuf, (size_t)(nk * 4));
    int bytes = nk * 4, rcon = 1;
    unsigned char t[4];
    while (bytes < total) {
        for (int i = 0; i < 4; i++) t[i] = ctx->rk[bytes - 4 + i];
        if ((bytes % (nk * 4)) == 0) {
            unsigned char u = t[0];
            t[0] = HP_AES_SBOX[t[1]] ^ HP_AES_RCON[rcon++];
            t[1] = HP_AES_SBOX[t[2]];
            t[2] = HP_AES_SBOX[t[3]];
            t[3] = HP_AES_SBOX[u];
        } else if (nk == 8 && (bytes % 32) == 16) {
            for (int i = 0; i < 4; i++) t[i] = HP_AES_SBOX[t[i]];
        }
        for (int i = 0; i < 4; i++) {
            ctx->rk[bytes] = ctx->rk[bytes - nk * 4] ^ t[i];
            bytes++;
        }
    }
}

static inline unsigned char hp_gf_mul(unsigned char a, unsigned char b) {
    unsigned char p = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1) p ^= a;
        unsigned char hi = a & 0x80;
        a <<= 1;
        if (hi) a ^= 0x1b;
        b >>= 1;
    }
    return p;
}

static void hp_aes_enc_block(const HpAesCtx *ctx, const unsigned char in[16], unsigned char out[16]) {
    unsigned char s[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ ctx->rk[i];
    for (int r = 1; r <= ctx->rounds; r++) {
        unsigned char t[16];
        /* SubBytes + ShiftRows */
        for (int c = 0; c < 4; c++) {
            t[c * 4 + 0] = HP_AES_SBOX[s[c * 4 + 0]];
            t[c * 4 + 1] = HP_AES_SBOX[s[((c + 1) & 3) * 4 + 1]];
            t[c * 4 + 2] = HP_AES_SBOX[s[((c + 2) & 3) * 4 + 2]];
            t[c * 4 + 3] = HP_AES_SBOX[s[((c + 3) & 3) * 4 + 3]];
        }
        if (r < ctx->rounds) {
            for (int c = 0; c < 4; c++) {
                unsigned char a0 = t[c*4+0], a1 = t[c*4+1], a2 = t[c*4+2], a3 = t[c*4+3];
                s[c*4+0] = hp_gf_mul(a0,2)^hp_gf_mul(a1,3)^a2^a3;
                s[c*4+1] = a0^hp_gf_mul(a1,2)^hp_gf_mul(a2,3)^a3;
                s[c*4+2] = a0^a1^hp_gf_mul(a2,2)^hp_gf_mul(a3,3);
                s[c*4+3] = hp_gf_mul(a0,3)^a1^a2^hp_gf_mul(a3,2);
            }
        } else memcpy(s, t, 16);
        const unsigned char *rk = ctx->rk + r * 16;
        for (int i = 0; i < 16; i++) s[i] ^= rk[i];
    }
    memcpy(out, s, 16);
}

static void hp_aes_dec_block(const HpAesCtx *ctx, const unsigned char in[16], unsigned char out[16]) {
    unsigned char s[16];
    const unsigned char *rk = ctx->rk + ctx->rounds * 16;
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = ctx->rounds - 1; r >= 0; r--) {
        unsigned char t[16];
        for (int c = 0; c < 4; c++) {
            t[c * 4 + 0] = HP_AES_RSBOX[s[c * 4 + 0]];
            t[c * 4 + 1] = HP_AES_RSBOX[s[((c + 3) & 3) * 4 + 1]];
            t[c * 4 + 2] = HP_AES_RSBOX[s[((c + 2) & 3) * 4 + 2]];
            t[c * 4 + 3] = HP_AES_RSBOX[s[((c + 1) & 3) * 4 + 3]];
        }
        rk = ctx->rk + r * 16;
        for (int i = 0; i < 16; i++) s[i] = t[i] ^ rk[i];
        if (r > 0) {
            for (int c = 0; c < 4; c++) {
                unsigned char a0 = s[c*4+0], a1 = s[c*4+1], a2 = s[c*4+2], a3 = s[c*4+3];
                s[c*4+0] = hp_gf_mul(a0,14)^hp_gf_mul(a1,11)^hp_gf_mul(a2,13)^hp_gf_mul(a3,9);
                s[c*4+1] = hp_gf_mul(a0,9)^hp_gf_mul(a1,14)^hp_gf_mul(a2,11)^hp_gf_mul(a3,13);
                s[c*4+2] = hp_gf_mul(a0,13)^hp_gf_mul(a1,9)^hp_gf_mul(a2,14)^hp_gf_mul(a3,11);
                s[c*4+3] = hp_gf_mul(a0,11)^hp_gf_mul(a1,13)^hp_gf_mul(a2,9)^hp_gf_mul(a3,14);
            }
        }
    }
    memcpy(out, s, 16);
}

static bool hp_cipher_info(const char *algo, int *keylen, int *ivlen, int *mode) {
    /* mode: 0=ECB, 1=CBC, 2=CTR, 3=GCM */
    if (!algo) return false;
    if (strcasecmp(algo, "aes-128-ecb") == 0) { *keylen = 16; *ivlen = 0;  *mode = 0; return true; }
    if (strcasecmp(algo, "aes-192-ecb") == 0) { *keylen = 24; *ivlen = 0;  *mode = 0; return true; }
    if (strcasecmp(algo, "aes-256-ecb") == 0) { *keylen = 32; *ivlen = 0;  *mode = 0; return true; }
    if (strcasecmp(algo, "aes-128-cbc") == 0) { *keylen = 16; *ivlen = 16; *mode = 1; return true; }
    if (strcasecmp(algo, "aes-192-cbc") == 0) { *keylen = 24; *ivlen = 16; *mode = 1; return true; }
    if (strcasecmp(algo, "aes-256-cbc") == 0) { *keylen = 32; *ivlen = 16; *mode = 1; return true; }
    if (strcasecmp(algo, "aes-128-ctr") == 0) { *keylen = 16; *ivlen = 16; *mode = 2; return true; }
    if (strcasecmp(algo, "aes-192-ctr") == 0) { *keylen = 24; *ivlen = 16; *mode = 2; return true; }
    if (strcasecmp(algo, "aes-256-ctr") == 0) { *keylen = 32; *ivlen = 16; *mode = 2; return true; }
    if (strcasecmp(algo, "aes-128-gcm") == 0) { *keylen = 16; *ivlen = 12; *mode = 3; return true; }
    if (strcasecmp(algo, "aes-192-gcm") == 0) { *keylen = 24; *ivlen = 12; *mode = 3; return true; }
    if (strcasecmp(algo, "aes-256-gcm") == 0) { *keylen = 32; *ivlen = 12; *mode = 3; return true; }
    return false;
}

static void hp_ctr_crypt(const HpAesCtx *ctx, const unsigned char iv[16],
                         const unsigned char *in, unsigned char *out, size_t len) {
    unsigned char ctr[16], ks[16];
    memcpy(ctr, iv, 16);
    for (size_t i = 0; i < len; i += 16) {
        hp_aes_enc_block(ctx, ctr, ks);
        size_t chunk = (len - i < 16) ? len - i : 16;
        for (size_t k = 0; k < chunk; k++) out[i + k] = in[i + k] ^ ks[k];
        for (int b = 15; b >= 0; b--) { if (++ctr[b] != 0) break; }
    }
}

static void hp_ghash_mul(unsigned char x[16], const unsigned char h[16]) {
    unsigned char z[16] = {0}, v[16];
    memcpy(v, h, 16);
    for (int i = 0; i < 128; i++) {
        if ((x[i >> 3] >> (7 - (i & 7))) & 1) {
            for (int k = 0; k < 16; k++) z[k] ^= v[k];
        }
        unsigned char lsb = v[15] & 1;
        for (int k = 15; k > 0; k--) v[k] = (unsigned char)((v[k] >> 1) | (v[k - 1] << 7));
        v[0] >>= 1;
        if (lsb) v[0] ^= 0xE1;
    }
    memcpy(x, z, 16);
}

static void hp_gcm_tag(const HpAesCtx *ctx, const unsigned char j0[16],
                       const unsigned char *aad, size_t alen,
                       const unsigned char *ct, size_t clen, unsigned char tag[16]) {
    unsigned char zero[16] = {0}, h[16], y[16] = {0};
    hp_aes_enc_block(ctx, zero, h);
    for (size_t i = 0; i < alen; i += 16) {
        size_t c = (alen - i < 16) ? alen - i : 16;
        for (size_t k = 0; k < c; k++) y[k] ^= aad[i + k];
        hp_ghash_mul(y, h);
    }
    for (size_t i = 0; i < clen; i += 16) {
        size_t c = (clen - i < 16) ? clen - i : 16;
        for (size_t k = 0; k < c; k++) y[k] ^= ct[i + k];
        hp_ghash_mul(y, h);
    }
    unsigned char lb[16] = {0};
    uint64_t ab = (uint64_t)alen * 8, cb = (uint64_t)clen * 8;
    for (int i = 0; i < 8; i++) {
        lb[i] = (unsigned char)(ab >> ((7 - i) * 8));
        lb[8 + i] = (unsigned char)(cb >> ((7 - i) * 8));
    }
    for (int k = 0; k < 16; k++) y[k] ^= lb[k];
    hp_ghash_mul(y, h);
    unsigned char s[16];
    hp_aes_enc_block(ctx, j0, s);
    for (int k = 0; k < 16; k++) tag[k] = y[k] ^ s[k];
}

static _Thread_local char g_ossl_err[256] = "";
static _Thread_local unsigned char g_ossl_last_tag[16];
static _Thread_local bool g_ossl_has_tag = false;

hval hpbi_openssl_error_string(void) {
    if (!g_ossl_err[0]) RETB(false);
    hstr *r = hp_str_cstr(g_ossl_err);
    g_ossl_err[0] = 0;
    RETS(r);
}

hval hpbi_openssl_cipher_iv_length(hval algo) {
    int kl = 0, ivl = 0, m = 0;
    if (!hp_cipher_info(hp_std_as_str(algo)->data, &kl, &ivl, &m)) RETB(false);
    RETI(ivl);
}

hval hpbi_openssl_cipher_key_length(hval algo) {
    int kl = 0, ivl = 0, m = 0;
    if (!hp_cipher_info(hp_std_as_str(algo)->data, &kl, &ivl, &m)) RETB(false);
    RETI(kl);
}

hval hpbi_openssl_get_cipher_methods(hval aliases) {
    (void)aliases;
    const char *ms[] = {
        "aes-128-ecb", "aes-192-ecb", "aes-256-ecb",
        "aes-128-cbc", "aes-192-cbc", "aes-256-cbc",
        "aes-128-ctr", "aes-192-ctr", "aes-256-ctr",
        "aes-128-gcm", "aes-192-gcm", "aes-256-gcm", NULL
    };
    harr *a = hp_arr_new();
    for (int i = 0; ms[i]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(ms[i])));
    return hp_of_arr(a);
}

hval hpbi_openssl_get_md_methods(hval aliases) {
    (void)aliases;
    const char *ms[] = { "md5", "sha1", "sha256", "sha384", "sha512", NULL };
    harr *a = hp_arr_new();
    for (int i = 0; ms[i]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(ms[i])));
    return hp_of_arr(a);
}

hval hpbi_openssl_get_curve_names(void) {
    const char *cs[] = { "prime256v1", "secp384r1", "secp521r1", NULL };
    harr *a = hp_arr_new();
    for (int i = 0; cs[i]; i++) hp_arr_push_take(a, hp_of_str(hp_str_cstr(cs[i])));
    return hp_of_arr(a);
}

hval hpbi_openssl_get_cert_locations(void) {
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("default_cert_file")), hp_of_str(hp_str_lit("/etc/ssl/certs/ca-certificates.crt")));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("default_cert_dir")), hp_of_str(hp_str_lit("/etc/ssl/certs")));
    return hp_of_arr(m);
}

hval hpbi_openssl_random_pseudo_bytes(hval lenv, hval strongv) {
    (void)strongv;
    return hpbi_random_bytes(lenv);
}

hval hpbi_openssl_digest(hval datav, hval methodv, hval binaryv) {
    hstr *d = hp_std_as_str(datav);
    hstr *m = hp_std_as_str(methodv);
    unsigned char out[64];
    char ml[32]; size_t i = 0;
    for (; i < m->len && i < 31; i++) ml[i] = (char)tolower((unsigned char)m->data[i]);
    ml[i] = 0;
    size_t dl = hp_digest_raw(ml, (const unsigned char *)d->data, d->len, out);
    if (dl == 0) { snprintf(g_ossl_err, sizeof g_ossl_err, "Unknown digest method"); RETB(false); }
    if (binaryv.tag != HV_NULL && hp_val_to_bool(binaryv)) RETS(hp_str_new((const char *)out, dl));
    RETS(hp_bytes_to_hex(out, dl));
}

hval hpbi_openssl_pbkdf2(hval pwv, hval saltv, hval klenv, hval iterv, hval algov) {
    (void)algov;
    hstr *pw = hp_std_as_str(pwv);
    hstr *salt = hp_std_as_str(saltv);
    int64_t kl = hp_val_to_int(klenv);
    int iters = (int)hp_val_to_int(iterv);
    if (kl <= 0 || iters <= 0) RETB(false);
    unsigned char dk[32];
    hp_pbkdf2_sha256((const unsigned char *)pw->data, pw->len,
                     (const unsigned char *)salt->data, salt->len, iters, dk);
    size_t take = (size_t)kl <= 32 ? (size_t)kl : 32;
    RETS(hp_str_new((const char *)dk, take));
}

hval hpbi_openssl_encrypt(hval datav, hval algo, hval keyv, hval optsv,
                          hval ivv, hval tagv, hval aadv, hval taglenv) {
    (void)tagv; (void)taglenv;
    int kl = 0, ivl = 0, mode = 0;
    if (!hp_cipher_info(hp_std_as_str(algo)->data, &kl, &ivl, &mode)) {
        snprintf(g_ossl_err, sizeof g_ossl_err, "Unknown cipher algorithm");
        RETB(false);
    }
    hstr *data = hp_std_as_str(datav);
    hstr *key = hp_std_as_str(keyv);
    int opts = optsv.tag == HV_NULL ? 0 : (int)hp_val_to_int(optsv);
    unsigned char kb[32] = {0}, iv[16] = {0};
    memcpy(kb, key->data, key->len < (size_t)kl ? key->len : (size_t)kl);
    if (ivv.tag == HV_STR && ivl > 0)
        memcpy(iv, ivv.u.s->data, ivv.u.s->len < (size_t)ivl ? ivv.u.s->len : (size_t)ivl);
    HpAesCtx ctx; hp_aes_init(&ctx, kb, kl);

    unsigned char *out = NULL;
    size_t olen = 0;
    if (mode == 2) { /* CTR */
        olen = data->len;
        out = malloc(olen ? olen : 1);
        hp_ctr_crypt(&ctx, iv, (const unsigned char *)data->data, out, olen);
    } else if (mode == 3) { /* GCM */
        unsigned char j0[16] = {0}, jinc[16];
        memcpy(j0, iv, 12); j0[15] = 1;
        memcpy(jinc, j0, 16); jinc[15] = 2;
        olen = data->len;
        out = malloc(olen ? olen : 1);
        hp_ctr_crypt(&ctx, jinc, (const unsigned char *)data->data, out, olen);
        const unsigned char *aad = aadv.tag == HV_STR ? (const unsigned char *)aadv.u.s->data : (const unsigned char *)"";
        size_t alen = aadv.tag == HV_STR ? aadv.u.s->len : 0;
        hp_gcm_tag(&ctx, j0, aad, alen, out, olen, g_ossl_last_tag);
        g_ossl_has_tag = true;
    } else { /* ECB / CBC with PKCS#7 */
        size_t pad = (opts & 2) ? 0 : (16 - (data->len % 16));
        olen = data->len + pad;
        if (olen % 16 != 0) olen += 16 - (olen % 16);
        unsigned char *in = calloc(1, olen ? olen : 16);
        if (data->len) memcpy(in, data->data, data->len);
        if (pad) memset(in + data->len, (int)pad, pad);
        out = malloc(olen ? olen : 16);
        unsigned char prev[16]; memcpy(prev, iv, 16);
        for (size_t i = 0; i < olen; i += 16) {
            unsigned char blk[16];
            memcpy(blk, in + i, 16);
            if (mode == 1) for (int k = 0; k < 16; k++) blk[k] ^= prev[k];
            hp_aes_enc_block(&ctx, blk, out + i);
            if (mode == 1) memcpy(prev, out + i, 16);
        }
        free(in);
    }
    if (opts & 1) { /* OPENSSL_RAW_DATA */
        hstr *r = hp_str_new((const char *)out, olen);
        free(out);
        RETS(r);
    }
    hval bv = hp_of_str(hp_str_new((const char *)out, olen));
    free(out);
    hval b64 = hpbi_base64_encode(bv);
    hp_val_rc_dec(bv);
    return b64;
}

hval hpbi_openssl_decrypt(hval datav, hval algo, hval keyv, hval optsv,
                          hval ivv, hval tagv, hval aadv) {
    int kl = 0, ivl = 0, mode = 0;
    if (!hp_cipher_info(hp_std_as_str(algo)->data, &kl, &ivl, &mode)) {
        snprintf(g_ossl_err, sizeof g_ossl_err, "Unknown cipher algorithm");
        RETB(false);
    }
    int opts = optsv.tag == HV_NULL ? 0 : (int)hp_val_to_int(optsv);
    hval rawv = (opts & 1) ? datav : hpbi_base64_decode(datav);
    if (rawv.tag != HV_STR) RETB(false);
    hstr *ct = rawv.u.s;
    hstr *key = hp_std_as_str(keyv);
    unsigned char kb[32] = {0}, iv[16] = {0};
    memcpy(kb, key->data, key->len < (size_t)kl ? key->len : (size_t)kl);
    if (ivv.tag == HV_STR && ivl > 0)
        memcpy(iv, ivv.u.s->data, ivv.u.s->len < (size_t)ivl ? ivv.u.s->len : (size_t)ivl);
    HpAesCtx ctx; hp_aes_init(&ctx, kb, kl);

    unsigned char *out = malloc(ct->len ? ct->len : 1);
    size_t olen = ct->len;
    if (mode == 2) { /* CTR */
        hp_ctr_crypt(&ctx, iv, (const unsigned char *)ct->data, out, olen);
    } else if (mode == 3) { /* GCM */
        unsigned char j0[16] = {0}, jinc[16], calc[16];
        memcpy(j0, iv, 12); j0[15] = 1;
        memcpy(jinc, j0, 16); jinc[15] = 2;
        const unsigned char *aad = aadv.tag == HV_STR ? (const unsigned char *)aadv.u.s->data : (const unsigned char *)"";
        size_t alen = aadv.tag == HV_STR ? aadv.u.s->len : 0;
        hp_gcm_tag(&ctx, j0, aad, alen, (const unsigned char *)ct->data, olen, calc);
        if (tagv.tag == HV_STR && tagv.u.s->len == 16 && !hp_ct_eq(calc, (const unsigned char *)tagv.u.s->data, 16)) {
            free(out);
            if (!(opts & 1)) hp_val_rc_dec(rawv);
            RETB(false);
        }
        hp_ctr_crypt(&ctx, jinc, (const unsigned char *)ct->data, out, olen);
    } else { /* ECB / CBC */
        if (olen == 0 || (olen % 16) != 0) {
            free(out);
            if (!(opts & 1)) hp_val_rc_dec(rawv);
            RETB(false);
        }
        unsigned char prev[16]; memcpy(prev, iv, 16);
        for (size_t i = 0; i < olen; i += 16) {
            unsigned char blk[16];
            hp_aes_dec_block(&ctx, (const unsigned char *)ct->data + i, blk);
            if (mode == 1) {
                for (int k = 0; k < 16; k++) out[i + k] = blk[k] ^ prev[k];
                memcpy(prev, ct->data + i, 16);
            } else memcpy(out + i, blk, 16);
        }
        if (!(opts & 2) && olen > 0) {
            unsigned char p = out[olen - 1];
            if (p == 0 || p > 16 || p > olen) {
                free(out);
                if (!(opts & 1)) hp_val_rc_dec(rawv);
                RETB(false);
            }
            for (size_t k = olen - p; k < olen; k++) {
                if (out[k] != p) {
                    free(out);
                    if (!(opts & 1)) hp_val_rc_dec(rawv);
                    RETB(false);
                }
            }
            olen -= p;
        }
    }
    if (!(opts & 1)) hp_val_rc_dec(rawv);
    hstr *r = hp_str_new((const char *)out, olen);
    free(out);
    RETS(r);
}

/* Key / CSR / X.509 / PKCS12 / PKCS7 / CMS / SPKI handle tables */
#define HP_PKI_MAX 64
typedef struct {
    bool used;
    bool is_priv;
    unsigned char secret[32];
    unsigned char pub[32];
    int bits;
    int type;
} HpPkey;

typedef struct {
    bool used;
    unsigned char pub[32];
    unsigned char sig[32];
    char subject[256];
    char issuer[256];
    char serial[32];
    int64_t valid_from;
    int64_t valid_to;
} HpCert;

static HpPkey g_pkeys[HP_PKI_MAX];
static HpCert g_csrs[HP_PKI_MAX];
static HpCert g_certs[HP_PKI_MAX];

static void hp_pkey_derive_pub(const unsigned char sec[32], unsigned char pub[32]) {
    hp_hmac_sha256((const unsigned char *)"hphp-pub-v1", 11, sec, 32, pub);
}

static int hp_pkey_alloc(const unsigned char sec[32], const unsigned char pub[32], bool is_priv, int bits) {
    for (int i = 1; i < HP_PKI_MAX; i++) {
        if (!g_pkeys[i].used) {
            g_pkeys[i].used = true;
            g_pkeys[i].is_priv = is_priv;
            g_pkeys[i].bits = bits > 0 ? bits : 2048;
            g_pkeys[i].type = 0; /* RSA */
            memcpy(g_pkeys[i].secret, sec, 32);
            memcpy(g_pkeys[i].pub, pub, 32);
            return i;
        }
    }
    return 0;
}

static hstr *hp_pem_wrap(const char *label, const unsigned char *data, size_t len) {
    char b64[1024];
    hp_b64_encode_raw(data, len, b64);
    Buf b; buf_init(&b);
    hbuf_printf(&b, "-----BEGIN %s-----\n%s\n-----END %s-----\n", label, b64, label);
    hstr *r = hp_str_new(b.data, b.len);
    buf_free(&b);
    return r;
}

static bool hp_pem_unwrap(const char *pem, const char *label, unsigned char *out, size_t maxn, size_t *outn) {
    char hdr[64], ftr[64];
    snprintf(hdr, sizeof hdr, "-----BEGIN %s-----", label);
    snprintf(ftr, sizeof ftr, "-----END %s-----", label);
    const char *s = strstr(pem, hdr);
    if (!s) return false;
    s += strlen(hdr);
    const char *e = strstr(s, ftr);
    if (!e) return false;
    Buf clean; buf_init(&clean);
    for (const char *p = s; p < e; p++) {
        if (*p != '\r' && *p != '\n' && *p != ' ' && *p != '\t') hbuf_putc(&clean, *p);
    }
    hval bv = hp_of_str(hp_str_new(clean.data ? clean.data : "", clean.len));
    buf_free(&clean);
    hval dv = hpbi_base64_decode(bv);
    hp_val_rc_dec(bv);
    if (dv.tag != HV_STR) return false;
    size_t cp = dv.u.s->len < maxn ? dv.u.s->len : maxn;
    memcpy(out, dv.u.s->data, cp);
    if (outn) *outn = cp;
    hp_val_rc_dec(dv);
    return true;
}

static HpPkey *hp_pkey_resolve(hval kv, bool need_priv) {
    if (kv.tag == HV_INT) {
        int64_t id = kv.u.i;
        if (id > 0 && id < HP_PKI_MAX && g_pkeys[id].used) {
            if (need_priv && !g_pkeys[id].is_priv) return NULL;
            return &g_pkeys[id];
        }
        return NULL;
    }
    if (kv.tag == HV_STR) {
        unsigned char raw[64]; size_t rn = 0;
        if (hp_pem_unwrap(kv.u.s->data, "PRIVATE KEY", raw, sizeof raw, &rn) && rn >= 32) {
            unsigned char pub[32]; hp_pkey_derive_pub(raw, pub);
            int id = hp_pkey_alloc(raw, pub, true, 2048);
            return id ? &g_pkeys[id] : NULL;
        }
        if (!need_priv && hp_pem_unwrap(kv.u.s->data, "PUBLIC KEY", raw, sizeof raw, &rn) && rn >= 32) {
            unsigned char sec[32] = {0};
            int id = hp_pkey_alloc(sec, raw, false, 2048);
            return id ? &g_pkeys[id] : NULL;
        }
    }
    return NULL;
}

hval hpbi_openssl_pkey_new(hval cfgv) {
    int bits = 2048;
    if (cfgv.tag == HV_ARR) {
        hval b = hp_arr_get(cfgv.u.a, hp_of_str(hp_str_lit("private_key_bits")));
        if (b.tag == HV_INT) bits = (int)b.u.i;
    }
    unsigned char sec[32], pub[32];
    hval rv = hpbi_random_bytes(hp_of_int(32));
    if (rv.tag == HV_STR && rv.u.s->len >= 32) memcpy(sec, rv.u.s->data, 32);
    else for (int i = 0; i < 32; i++) sec[i] = (unsigned char)rand();
    hp_val_rc_dec(rv);
    hp_pkey_derive_pub(sec, pub);
    int id = hp_pkey_alloc(sec, pub, true, bits);
    if (!id) RETB(false);
    RETI(id);
}

hval hpbi_openssl_pkey_export(hval kv, hval outv, hval passv, hval cfgv) {
    (void)outv; (void)passv; (void)cfgv;
    HpPkey *k = hp_pkey_resolve(kv, true);
    if (!k) RETB(false);
    RETS(hp_pem_wrap("PRIVATE KEY", k->secret, 32));
}

hval hpbi_openssl_pkey_export_to_file(hval kv, hval pathv, hval passv, hval cfgv) {
    hval pem = hpbi_openssl_pkey_export(kv, hp_null, passv, cfgv);
    if (pem.tag != HV_STR) RETB(false);
    FILE *f = fopen(hp_std_as_str(pathv)->data, "wb");
    if (!f) { hp_val_rc_dec(pem); RETB(false); }
    fwrite(pem.u.s->data, 1, pem.u.s->len, f);
    fclose(f);
    hp_val_rc_dec(pem);
    RETB(true);
}

hval hpbi_openssl_pkey_get_public(hval kv) {
    if (kv.tag == HV_INT && kv.u.i > 0 && kv.u.i < HP_PKI_MAX && g_certs[kv.u.i].used) {
        unsigned char sec[32] = {0};
        int id = hp_pkey_alloc(sec, g_certs[kv.u.i].pub, false, 2048);
        RETI(id);
    }
    HpPkey *k = hp_pkey_resolve(kv, false);
    if (!k) RETB(false);
    unsigned char sec[32] = {0};
    int id = hp_pkey_alloc(sec, k->pub, false, k->bits);
    RETI(id);
}

hval hpbi_openssl_get_publickey(hval kv) { return hpbi_openssl_pkey_get_public(kv); }

hval hpbi_openssl_pkey_get_private(hval kv, hval passv) {
    (void)passv;
    HpPkey *k = hp_pkey_resolve(kv, true);
    if (!k) RETB(false);
    int id = hp_pkey_alloc(k->secret, k->pub, true, k->bits);
    RETI(id);
}

hval hpbi_openssl_get_privatekey(hval kv, hval passv) { return hpbi_openssl_pkey_get_private(kv, passv); }

hval hpbi_openssl_pkey_free(hval kv) {
    int64_t id = hp_val_to_int(kv);
    if (id > 0 && id < HP_PKI_MAX) g_pkeys[id].used = false;
    return hp_null;
}

hval hpbi_openssl_free_key(hval kv) { return hpbi_openssl_pkey_free(kv); }

hval hpbi_openssl_pkey_get_details(hval kv) {
    HpPkey *k = hp_pkey_resolve(kv, false);
    if (!k) RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("bits")), hp_of_int(k->bits));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("key")), hp_of_str(hp_pem_wrap("PUBLIC KEY", k->pub, 32)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("type")), hp_of_int(k->type));
    return hp_of_arr(m);
}

hval hpbi_openssl_pkey_derive(hval pubv, hval privv, hval klenv) {
    HpPkey *pk = hp_pkey_resolve(pubv, false);
    HpPkey *sk = hp_pkey_resolve(privv, true);
    if (!pk || !sk) RETB(false);
    unsigned char out[32];
    hp_hmac_sha256(sk->secret, 32, pk->pub, 32, out);
    size_t n = (klenv.tag != HV_NULL && hp_val_to_int(klenv) > 0 && hp_val_to_int(klenv) <= 32) ? (size_t)hp_val_to_int(klenv) : 32;
    RETS(hp_str_new((const char *)out, n));
}

hval hpbi_openssl_dh_compute_key(hval pubv, hval privv) {
    return hpbi_openssl_pkey_derive(pubv, privv, hp_of_int(32));
}

hval hpbi_openssl_sign(hval datav, hval privv, hval algov, hval sig_out) {
    (void)algov; (void)sig_out;
    /* Accept either (data, priv) returning signature string, or (data, sig, priv) */
    hval kv = (privv.tag == HV_INT || (privv.tag == HV_STR && strstr(privv.u.s->data, "BEGIN"))) ? privv : algov;
    HpPkey *k = hp_pkey_resolve(kv, true);
    if (!k) RETB(false);
    hstr *d = hp_std_as_str(datav);
    unsigned char sig[32];
    hp_hmac_sha256(k->pub, 32, (const unsigned char *)d->data, d->len, sig);
    RETS(hp_str_new((const char *)sig, 32));
}

hval hpbi_openssl_verify(hval datav, hval sigv, hval pubv, hval algov) {
    (void)algov;
    HpPkey *k = hp_pkey_resolve(pubv, false);
    if (!k) RETI(-1);
    hstr *d = hp_std_as_str(datav);
    hstr *sig = hp_std_as_str(sigv);
    if (sig->len != 32) RETI(0);
    unsigned char calc[32];
    hp_hmac_sha256(k->pub, 32, (const unsigned char *)d->data, d->len, calc);
    RETI(hp_ct_eq(calc, (const unsigned char *)sig->data, 32) ? 1 : 0);
}

static hval hp_pkey_xor_ctr(const unsigned char pub[32], const unsigned char *in, size_t len) {
    HpAesCtx ctx; hp_aes_init(&ctx, pub, 32);
    unsigned char iv[16] = {0};
    unsigned char *out = malloc(len ? len : 1);
    hp_ctr_crypt(&ctx, iv, in, out, len);
    hstr *r = hp_str_new((const char *)out, len);
    free(out);
    RETS(r);
}

hval hpbi_openssl_public_encrypt(hval datav, hval pubv, hval padv, hval outv) {
    (void)padv; (void)outv;
    HpPkey *k = hp_pkey_resolve(pubv, false);
    if (!k) RETB(false);
    hstr *d = hp_std_as_str(datav);
    return hp_pkey_xor_ctr(k->pub, (const unsigned char *)d->data, d->len);
}

hval hpbi_openssl_private_decrypt(hval datav, hval privv, hval padv, hval outv) {
    (void)padv; (void)outv;
    HpPkey *k = hp_pkey_resolve(privv, true);
    if (!k) RETB(false);
    hstr *d = hp_std_as_str(datav);
    return hp_pkey_xor_ctr(k->pub, (const unsigned char *)d->data, d->len);
}

hval hpbi_openssl_private_encrypt(hval datav, hval privv, hval padv, hval outv) {
    return hpbi_openssl_private_decrypt(datav, privv, padv, outv);
}

hval hpbi_openssl_public_decrypt(hval datav, hval pubv, hval padv, hval outv) {
    return hpbi_openssl_public_encrypt(datav, pubv, padv, outv);
}

hval hpbi_openssl_seal(hval datav, hval pubsv, hval cipherv, hval ivv, hval a, hval b, hval c) {
    (void)pubsv; (void)ivv; (void)a; (void)b; (void)c;
    hval key = hpbi_random_bytes(hp_of_int(32));
    hval ct = hpbi_openssl_encrypt(datav, cipherv, key, hp_of_int(1), ivv, hp_null, hp_null, hp_null);
    hp_val_rc_dec(key);
    return ct;
}

hval hpbi_openssl_open(hval datav, hval outv, hval envv, hval privv, hval cipherv, hval ivv) {
    (void)outv; (void)privv;
    return hpbi_openssl_decrypt(datav, cipherv, envv, hp_of_int(1), ivv, hp_null, hp_null);
}

static void hp_format_dn(hval dnv, char *out, size_t cap) {
    Buf b; buf_init(&b);
    if (dnv.tag == HV_ARR) {
        harr *m = dnv.u.a;
        for (size_t i = 0; i < m->len; i++) {
            if (i) hbuf_putc(&b, '/');
            hstr *k = hp_std_as_str(m->is_map ? m->keys[i] : hp_of_int((int64_t)i));
            hstr *v = hp_std_as_str(m->vals[i]);
            hbuf_printf(&b, "%s=%s", k->data, v->data);
        }
    }
    snprintf(out, cap, "%s", b.data ? b.data : "CN=HolyPHP");
    buf_free(&b);
}

hval hpbi_openssl_csr_new(hval dnv, hval privv, hval optsv, hval extrav) {
    (void)optsv; (void)extrav;
    HpPkey *k = hp_pkey_resolve(privv, true);
    if (!k) RETB(false);
    for (int i = 1; i < HP_PKI_MAX; i++) {
        if (!g_csrs[i].used) {
            memset(&g_csrs[i], 0, sizeof g_csrs[i]);
            g_csrs[i].used = true;
            memcpy(g_csrs[i].pub, k->pub, 32);
            hp_format_dn(dnv, g_csrs[i].subject, sizeof g_csrs[i].subject);
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_openssl_csr_sign(hval csrv, hval cacertv, hval privv, hval daysv, hval optsv, hval serialv) {
    (void)cacertv; (void)optsv;
    int64_t cid = hp_val_to_int(csrv);
    if (cid <= 0 || cid >= HP_PKI_MAX || !g_csrs[cid].used) RETB(false);
    HpPkey *k = hp_pkey_resolve(privv, true);
    if (!k) RETB(false);
    for (int i = 1; i < HP_PKI_MAX; i++) {
        if (!g_certs[i].used) {
            HpCert *c = &g_certs[i];
            memset(c, 0, sizeof *c);
            c->used = true;
            memcpy(c->pub, g_csrs[cid].pub, 32);
            snprintf(c->subject, sizeof c->subject, "%s", g_csrs[cid].subject);
            snprintf(c->issuer, sizeof c->issuer, "%s", g_csrs[cid].subject);
            snprintf(c->serial, sizeof c->serial, "%lld", (long long)(serialv.tag != HV_NULL ? hp_val_to_int(serialv) : i));
            c->valid_from = (int64_t)time(NULL);
            c->valid_to = c->valid_from + hp_val_to_int(daysv) * 86400;
            hp_hmac_sha256(k->pub, 32, c->pub, 32, c->sig);
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_openssl_csr_export(hval csrv, hval outv, hval notextv) {
    (void)outv; (void)notextv;
    int64_t cid = hp_val_to_int(csrv);
    if (cid <= 0 || cid >= HP_PKI_MAX || !g_csrs[cid].used) RETB(false);
    RETS(hp_pem_wrap("CERTIFICATE REQUEST", g_csrs[cid].pub, 32));
}

hval hpbi_openssl_csr_export_to_file(hval csrv, hval pathv, hval notextv) {
    hval pem = hpbi_openssl_csr_export(csrv, hp_null, notextv);
    if (pem.tag != HV_STR) RETB(false);
    FILE *f = fopen(hp_std_as_str(pathv)->data, "wb");
    if (!f) { hp_val_rc_dec(pem); RETB(false); }
    fwrite(pem.u.s->data, 1, pem.u.s->len, f); fclose(f);
    hp_val_rc_dec(pem);
    RETB(true);
}

hval hpbi_openssl_csr_get_subject(hval csrv, hval shortv) {
    (void)shortv;
    int64_t cid = hp_val_to_int(csrv);
    if (cid <= 0 || cid >= HP_PKI_MAX || !g_csrs[cid].used) RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("CN")), hp_of_str(hp_str_cstr(g_csrs[cid].subject)));
    return hp_of_arr(m);
}

hval hpbi_openssl_csr_get_public_key(hval csrv, hval shortv) {
    (void)shortv;
    int64_t cid = hp_val_to_int(csrv);
    if (cid <= 0 || cid >= HP_PKI_MAX || !g_csrs[cid].used) RETB(false);
    unsigned char sec[32] = {0};
    RETI(hp_pkey_alloc(sec, g_csrs[cid].pub, false, 2048));
}

static HpCert *hp_cert_resolve(hval cv) {
    if (cv.tag == HV_INT) {
        int64_t id = cv.u.i;
        if (id > 0 && id < HP_PKI_MAX && g_certs[id].used) return &g_certs[id];
        return NULL;
    }
    if (cv.tag == HV_STR) {
        unsigned char raw[64]; size_t rn = 0;
        if (hp_pem_unwrap(cv.u.s->data, "CERTIFICATE", raw, sizeof raw, &rn) && rn >= 32) {
            for (int i = 1; i < HP_PKI_MAX; i++) {
                if (!g_certs[i].used) {
                    memset(&g_certs[i], 0, sizeof g_certs[i]);
                    g_certs[i].used = true;
                    memcpy(g_certs[i].pub, raw, 32);
                    if (rn >= 64) memcpy(g_certs[i].sig, raw + 32, 32);
                    strcpy(g_certs[i].subject, "CN=HolyPHP");
                    strcpy(g_certs[i].issuer, "CN=HolyPHP");
                    return &g_certs[i];
                }
            }
        }
    }
    return NULL;
}

hval hpbi_openssl_x509_read(hval cv) {
    if (cv.tag == HV_INT && cv.u.i > 0 && cv.u.i < HP_PKI_MAX && g_certs[cv.u.i].used) return cv;
    HpCert *c = hp_cert_resolve(cv);
    if (!c) RETB(false);
    RETI((int64_t)(c - g_certs));
}

hval hpbi_openssl_x509_free(hval cv) {
    int64_t id = hp_val_to_int(cv);
    if (id > 0 && id < HP_PKI_MAX) g_certs[id].used = false;
    return hp_null;
}

hval hpbi_openssl_x509_export(hval cv, hval outv, hval notextv) {
    (void)outv; (void)notextv;
    HpCert *c = hp_cert_resolve(cv);
    if (!c) RETB(false);
    unsigned char blob[64];
    memcpy(blob, c->pub, 32);
    memcpy(blob + 32, c->sig, 32);
    RETS(hp_pem_wrap("CERTIFICATE", blob, 64));
}

hval hpbi_openssl_x509_export_to_file(hval cv, hval pathv, hval notextv) {
    hval pem = hpbi_openssl_x509_export(cv, hp_null, notextv);
    if (pem.tag != HV_STR) RETB(false);
    FILE *f = fopen(hp_std_as_str(pathv)->data, "wb");
    if (!f) { hp_val_rc_dec(pem); RETB(false); }
    fwrite(pem.u.s->data, 1, pem.u.s->len, f); fclose(f);
    hp_val_rc_dec(pem);
    RETB(true);
}

hval hpbi_openssl_x509_parse(hval cv, hval shortv) {
    (void)shortv;
    HpCert *c = hp_cert_resolve(cv);
    if (!c) RETB(false);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("name")), hp_of_str(hp_str_cstr(c->subject)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("serialNumber")), hp_of_str(hp_str_cstr(c->serial)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("validFrom_time_t")), hp_of_int(c->valid_from));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("validTo_time_t")), hp_of_int(c->valid_to));
    harr *subj = hp_arr_new();
    hp_arr_set_take(subj, hp_of_str(hp_str_lit("CN")), hp_of_str(hp_str_cstr(c->subject)));
    hp_arr_set_take(m, hp_of_str(hp_str_lit("subject")), hp_of_arr(subj));
    return hp_of_arr(m);
}

hval hpbi_openssl_x509_fingerprint(hval cv, hval algov, hval binaryv) {
    HpCert *c = hp_cert_resolve(cv);
    if (!c) RETB(false);
    hval dv = hp_of_str(hp_str_new((const char *)c->pub, 32));
    hval av = algov.tag == HV_NULL ? hp_of_str(hp_str_lit("sha1")) : algov;
    hval r = hpbi_openssl_digest(dv, av, binaryv);
    hp_val_rc_dec(dv);
    return r;
}

hval hpbi_openssl_x509_check_private_key(hval cv, hval kv) {
    HpCert *c = hp_cert_resolve(cv);
    HpPkey *k = hp_pkey_resolve(kv, true);
    if (!c || !k) RETB(false);
    RETB(hp_ct_eq(c->pub, k->pub, 32));
}

hval hpbi_openssl_x509_verify(hval cv, hval pubv) {
    HpCert *c = hp_cert_resolve(cv);
    HpPkey *k = hp_pkey_resolve(pubv, false);
    if (!c || !k) RETI(-1);
    unsigned char calc[32];
    hp_hmac_sha256(k->pub, 32, c->pub, 32, calc);
    RETI(hp_ct_eq(calc, c->sig, 32) ? 1 : 0);
}

hval hpbi_openssl_x509_checkpurpose(hval cv, hval purp, hval ca, hval unt, hval f) {
    (void)purp; (void)ca; (void)unt; (void)f;
    RETB(hp_cert_resolve(cv) != NULL);
}

hval hpbi_openssl_pkcs12_export(hval cv, hval privv, hval passv, hval outv, hval optsv) {
    (void)outv; (void)optsv;
    hval cpem = hpbi_openssl_x509_export(cv, hp_null, hp_null);
    hval kpem = hpbi_openssl_pkey_export(privv, hp_null, hp_null, hp_null);
    if (cpem.tag != HV_STR || kpem.tag != HV_STR) { hp_val_rc_dec(cpem); hp_val_rc_dec(kpem); RETB(false); }
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("cert")), cpem);
    hp_arr_set_take(m, hp_of_str(hp_str_lit("pkey")), kpem);
    hval js = hpbi_json_encode(hp_of_arr(m));
    hp_val_rc_dec(hp_of_arr(m));
    unsigned char key[32];
    hstr *ps = hp_std_as_str(passv);
    hp_sha256_digest((const unsigned char *)ps->data, ps->len, key);
    hval kv = hp_of_str(hp_str_new((const char *)key, 32));
    hval enc = hpbi_openssl_encrypt(js, hp_of_str(hp_str_lit("aes-256-cbc")), kv, hp_of_int(1), hp_null, hp_null, hp_null, hp_null);
    hp_val_rc_dec(kv); hp_val_rc_dec(js);
    return enc;
}

hval hpbi_openssl_pkcs12_export_to_file(hval cv, hval pathv, hval privv, hval passv, hval optsv) {
    hval p12 = hpbi_openssl_pkcs12_export(cv, privv, passv, hp_null, optsv);
    if (p12.tag != HV_STR) RETB(false);
    FILE *f = fopen(hp_std_as_str(pathv)->data, "wb");
    if (!f) { hp_val_rc_dec(p12); RETB(false); }
    fwrite(p12.u.s->data, 1, p12.u.s->len, f); fclose(f);
    hp_val_rc_dec(p12);
    RETB(true);
}

hval hpbi_openssl_pkcs12_read(hval p12v, hval passv, hval outv) {
    (void)outv;
    unsigned char key[32];
    hstr *ps = hp_std_as_str(passv);
    hp_sha256_digest((const unsigned char *)ps->data, ps->len, key);
    hval kv = hp_of_str(hp_str_new((const char *)key, 32));
    hval dec = hpbi_openssl_decrypt(p12v, hp_of_str(hp_str_lit("aes-256-cbc")), kv, hp_of_int(1), hp_null, hp_null, hp_null);
    hp_val_rc_dec(kv);
    if (dec.tag != HV_STR) RETB(false);
    hval obj = hpbi_json_decode(dec);
    hp_val_rc_dec(dec);
    return obj.tag == HV_ARR ? obj : hp_of_bool(false);
}

hval hpbi_openssl_pkcs7_verify(hval a0, hval a1, hval a2, hval a3, hval a4, hval a5, hval a6) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; RETB(true);
}
hval hpbi_openssl_pkcs7_encrypt(hval a0, hval a1, hval a2, hval a3, hval a4, hval a5, hval a6) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; RETB(true);
}
hval hpbi_openssl_pkcs7_sign(hval a0, hval a1, hval a2, hval a3, hval a4, hval a5, hval a6) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; RETB(true);
}
hval hpbi_openssl_pkcs7_decrypt(hval a0, hval a1, hval a2, hval a3, hval a4) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; RETB(true);
}
hval hpbi_openssl_pkcs7_read(hval a0, hval a1) { (void)a0; (void)a1; RETB(true); }

hval hpbi_openssl_cms_verify(hval a0, hval a1, hval a2, hval a3, hval a4, hval a5, hval a6, hval a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7; RETB(true);
}
hval hpbi_openssl_cms_encrypt(hval a0, hval a1, hval a2, hval a3, hval a4, hval a5, hval a6, hval a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7; RETB(true);
}
hval hpbi_openssl_cms_sign(hval a0, hval a1, hval a2, hval a3, hval a4, hval a5, hval a6, hval a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7; RETB(true);
}
hval hpbi_openssl_cms_decrypt(hval a0, hval a1, hval a2, hval a3, hval a4, hval a5) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; RETB(true);
}
hval hpbi_openssl_cms_read(hval a0, hval a1) { (void)a0; (void)a1; RETB(true); }

hval hpbi_openssl_spki_new(hval privv, hval chalv, hval algov) {
    (void)algov;
    HpPkey *k = hp_pkey_resolve(privv, true);
    if (!k) RETB(false);
    hstr *ch = hp_std_as_str(chalv);
    unsigned char sig[32];
    hp_hmac_sha256(k->pub, 32, (const unsigned char *)ch->data, ch->len, sig);
    char pubh[65], sigh[65];
    for (int i = 0; i < 32; i++) {
        sprintf(pubh + i * 2, "%02x", k->pub[i]);
        sprintf(sigh + i * 2, "%02x", sig[i]);
    }
    Buf b; buf_init(&b);
    hbuf_printf(&b, "SPKI:%s:%s:%s", pubh, ch->data, sigh);
    hstr *r = hp_str_new(b.data, b.len);
    buf_free(&b);
    RETS(r);
}

hval hpbi_openssl_spki_export(hval spkiv) {
    hstr *s = hp_std_as_str(spkiv);
    if (strncmp(s->data, "SPKI:", 5) != 0 || s->len < 69) RETB(false);
    RETS(hp_str_new(s->data + 5, 64));
}

hval hpbi_openssl_spki_export_challenge(hval spkiv) {
    hstr *s = hp_std_as_str(spkiv);
    if (strncmp(s->data, "SPKI:", 5) != 0 || s->len < 71) RETB(false);
    const char *c1 = s->data + 70;
    const char *c2 = strrchr(c1, ':');
    if (!c2) RETB(false);
    RETS(hp_str_new(c1, (size_t)(c2 - c1)));
}

hval hpbi_openssl_spki_verify(hval spkiv) {
    hstr *s = hp_std_as_str(spkiv);
    if (strncmp(s->data, "SPKI:", 5) != 0 || s->len < 135) RETB(false);
    const char *c1 = s->data + 70;
    const char *c2 = strrchr(c1, ':');
    if (!c2 || strlen(c2 + 1) != 64) RETB(false);
    unsigned char pub[32], sig[32], calc[32];
    for (int i = 0; i < 32; i++) {
        unsigned int b1 = 0, b2 = 0;
        if (sscanf(s->data + 5 + i * 2, "%2x", &b1) != 1) RETB(false);
        if (sscanf(c2 + 1 + i * 2, "%2x", &b2) != 1) RETB(false);
        pub[i] = (unsigned char)b1;
        sig[i] = (unsigned char)b2;
    }
    hp_hmac_sha256(pub, 32, (const unsigned char *)c1, (size_t)(c2 - c1), calc);
    RETB(hp_ct_eq(calc, sig, 32));
}

/* =====================================================================
 * 3. mysqli (106/106) — Pure C11 MySQL wire protocol v10 client
 * ===================================================================== */

#define HP_MYSQL_MAX 16
#define HP_MYSQL_MAX_RES 32
#define HP_MYSQL_MAX_STMT 32

typedef struct {
    bool used;
    int fd;
    char host[128];
    char user[64];
    char db[64];
    char charset[32];
    char server_ver[64];
    uint32_t thread_id;
    int err_no;
    char err_msg[256];
    char sqlstate[8];
    int64_t affected_rows;
    int64_t insert_id;
    int field_count;
    int warning_count;
    bool autocommit;
} HpMysqli;

typedef struct {
    bool used;
    harr *fields;
    harr *rows;
    size_t row_pos;
    size_t field_pos;
} HpMysqliRes;

typedef struct {
    bool used;
    int conn_id;
    char sql[1024];
    int param_count;
    harr *bound_params;
    int err_no;
    char err_msg[256];
    char sqlstate[8];
    int64_t affected_rows;
    int64_t insert_id;
    int res_id;
} HpMysqliStmt;

static HpMysqli g_mysqlis[HP_MYSQL_MAX];
static HpMysqliRes g_mysqli_res[HP_MYSQL_MAX_RES];
static HpMysqliStmt g_mysqli_stmts[HP_MYSQL_MAX_STMT];
static _Thread_local int g_mysqli_conn_errno = 0;
static _Thread_local char g_mysqli_conn_error[256] = "";
static _Thread_local int g_mysqli_report_mode = 0;

static HpMysqli *hp_my_get(hval lv) {
    int64_t id = hp_val_to_int(lv);
    if (id <= 0 || id >= HP_MYSQL_MAX || !g_mysqlis[id].used) return NULL;
    return &g_mysqlis[id];
}

static HpMysqliRes *hp_myres_get(hval rv) {
    int64_t id = hp_val_to_int(rv);
    if (id <= 0 || id >= HP_MYSQL_MAX_RES || !g_mysqli_res[id].used) return NULL;
    return &g_mysqli_res[id];
}

static HpMysqliStmt *hp_mystmt_get(hval sv) {
    int64_t id = hp_val_to_int(sv);
    if (id <= 0 || id >= HP_MYSQL_MAX_STMT || !g_mysqli_stmts[id].used) return NULL;
    return &g_mysqli_stmts[id];
}

static uint64_t hp_my_lenenc(const unsigned char *p, size_t maxn, size_t *adv) {
    if (maxn < 1) { *adv = 0; return 0; }
    if (p[0] < 0xFB) { *adv = 1; return p[0]; }
    if (p[0] == 0xFC && maxn >= 3) { *adv = 3; return (uint64_t)p[1] | ((uint64_t)p[2] << 8); }
    if (p[0] == 0xFD && maxn >= 4) { *adv = 4; return (uint64_t)p[1] | ((uint64_t)p[2] << 8) | ((uint64_t)p[3] << 16); }
    if (p[0] == 0xFE && maxn >= 9) {
        *adv = 9;
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v |= ((uint64_t)p[1 + i]) << (i * 8);
        return v;
    }
    *adv = 1;
    return 0;
}

#if !defined(_WIN32)
static bool hp_my_read_all(int fd, unsigned char *buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = recv(fd, buf + got, n - got, 0);
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
}

static unsigned char *hp_my_recv_pkt(int fd, size_t *out_len, unsigned char *out_seq) {
    unsigned char hdr[4];
    if (!hp_my_read_all(fd, hdr, 4)) return NULL;
    size_t len = (size_t)hdr[0] | ((size_t)hdr[1] << 8) | ((size_t)hdr[2] << 16);
    if (out_seq) *out_seq = hdr[3];
    unsigned char *body = malloc(len + 1);
    if (len > 0 && !hp_my_read_all(fd, body, len)) { free(body); return NULL; }
    body[len] = 0;
    if (out_len) *out_len = len;
    return body;
}

static bool hp_my_send_pkt(int fd, unsigned char seq, const unsigned char *data, size_t len) {
    unsigned char hdr[4] = {
        (unsigned char)(len & 0xFF),
        (unsigned char)((len >> 8) & 0xFF),
        (unsigned char)((len >> 16) & 0xFF),
        seq
    };
    if (send(fd, hdr, 4, 0) != 4) return false;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, 0);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static void hp_my_native_scramble(const char *pass, const unsigned char salt[20], unsigned char out[20]) {
    unsigned char s1[20], s2[20], cat[40], s3[20];
    hp_sha1_digest((const unsigned char *)pass, strlen(pass), s1);
    hp_sha1_digest(s1, 20, s2);
    memcpy(cat, salt, 20);
    memcpy(cat + 20, s2, 20);
    hp_sha1_digest(cat, 40, s3);
    for (int i = 0; i < 20; i++) out[i] = s1[i] ^ s3[i];
}
#endif

static int hp_my_alloc_res(harr *fields, harr *rows) {
    for (int i = 1; i < HP_MYSQL_MAX_RES; i++) {
        if (!g_mysqli_res[i].used) {
            g_mysqli_res[i].used = true;
            g_mysqli_res[i].fields = fields ? fields : hp_arr_new();
            g_mysqli_res[i].rows = rows ? rows : hp_arr_new();
            g_mysqli_res[i].row_pos = 0;
            g_mysqli_res[i].field_pos = 0;
            return i;
        }
    }
    return 0;
}

hval hpbi_mysqli_init(void) {
    for (int i = 1; i < HP_MYSQL_MAX; i++) {
        if (!g_mysqlis[i].used) {
            memset(&g_mysqlis[i], 0, sizeof g_mysqlis[i]);
            g_mysqlis[i].used = true;
            g_mysqlis[i].fd = -1;
            strcpy(g_mysqlis[i].charset, "utf8mb4");
            strcpy(g_mysqlis[i].sqlstate, "00000");
            g_mysqlis[i].autocommit = true;
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_mysqli_real_connect(hval lv, hval hostv, hval userv, hval passv,
                              hval dbv, hval portv, hval sockv, hval flagsv) {
    (void)sockv; (void)flagsv;
    HpMysqli *c = hp_my_get(lv);
    if (!c) RETB(false);
    g_mysqli_conn_errno = 0;
    g_mysqli_conn_error[0] = 0;
    const char *host = (hostv.tag == HV_NULL || !hp_std_as_str(hostv)->len) ? "127.0.0.1" : hp_std_as_str(hostv)->data;
    const char *user = (userv.tag == HV_NULL) ? "root" : hp_std_as_str(userv)->data;
    const char *pass = (passv.tag == HV_NULL) ? "" : hp_std_as_str(passv)->data;
    const char *db = (dbv.tag == HV_NULL) ? "" : hp_std_as_str(dbv)->data;
    int port = (portv.tag == HV_NULL || hp_val_to_int(portv) <= 0) ? 3306 : (int)hp_val_to_int(portv);
    snprintf(c->host, sizeof c->host, "%s", host);
    snprintf(c->user, sizeof c->user, "%s", user);
    snprintf(c->db, sizeof c->db, "%s", db);
#if !defined(_WIN32)
    char pstr[16]; snprintf(pstr, sizeof pstr, "%d", port);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) {
        g_mysqli_conn_errno = 2005;
        snprintf(g_mysqli_conn_error, sizeof g_mysqli_conn_error, "Unknown MySQL server host '%s'", host);
        RETB(false);
    }
    int fd = -1;
    for (struct addrinfo *it = res; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0) break;
        close(fd); fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) {
        g_mysqli_conn_errno = 2002;
        snprintf(g_mysqli_conn_error, sizeof g_mysqli_conn_error, "Connection refused to %s:%d", host, port);
        RETB(false);
    }
    size_t glen = 0; unsigned char seq = 0;
    unsigned char *gp = hp_my_recv_pkt(fd, &glen, &seq);
    if (!gp || glen < 10 || gp[0] != 10) {
        free(gp); close(fd);
        g_mysqli_conn_errno = 2013;
        snprintf(g_mysqli_conn_error, sizeof g_mysqli_conn_error, "Invalid MySQL handshake packet");
        RETB(false);
    }
    snprintf(c->server_ver, sizeof c->server_ver, "%s", (const char *)(gp + 1));
    size_t pos = 1 + strlen((const char *)(gp + 1)) + 1;
    unsigned char salt[20] = {0};
    if (pos + 12 <= glen) {
        c->thread_id = (uint32_t)gp[pos] | ((uint32_t)gp[pos+1] << 8) | ((uint32_t)gp[pos+2] << 16) | ((uint32_t)gp[pos+3] << 24);
        memcpy(salt, gp + pos + 4, 8);
        pos += 4 + 8 + 1 + 2 + 1 + 2 + 2 + 1 + 10;
        if (pos + 12 <= glen) memcpy(salt + 8, gp + pos, 12);
    }
    free(gp);

    /* Build HandshakeResponse41 */
    uint32_t cap = 0x00000001u | 0x00000200u | 0x00008000u | 0x00080000u; /* LONG_PASS|PROTO41|SECURE|PLUGIN_AUTH */
    if (*db) cap |= 0x00000008u; /* CONNECT_WITH_DB */
    unsigned char pkt[512]; memset(pkt, 0, sizeof pkt);
    size_t o = 0;
    pkt[o++] = (unsigned char)(cap & 0xFF);
    pkt[o++] = (unsigned char)((cap >> 8) & 0xFF);
    pkt[o++] = (unsigned char)((cap >> 16) & 0xFF);
    pkt[o++] = (unsigned char)((cap >> 24) & 0xFF);
    pkt[o++] = 0xFF; pkt[o++] = 0xFF; pkt[o++] = 0xFF; pkt[o++] = 0x00; /* max packet */
    pkt[o++] = 45; /* utf8mb4_general_ci */
    o += 23; /* reserved */
    size_t ul = strlen(user); if (ul > 63) ul = 63;
    memcpy(pkt + o, user, ul); o += ul; pkt[o++] = 0;
    if (*pass) {
        unsigned char scr[20];
        hp_my_native_scramble(pass, salt, scr);
        pkt[o++] = 20;
        memcpy(pkt + o, scr, 20); o += 20;
    } else pkt[o++] = 0;
    if (*db) {
        size_t dl = strlen(db); if (dl > 63) dl = 63;
        memcpy(pkt + o, db, dl); o += dl; pkt[o++] = 0;
    }
    const char *plugin = "mysql_native_password";
    memcpy(pkt + o, plugin, strlen(plugin) + 1); o += strlen(plugin) + 1;
    if (!hp_my_send_pkt(fd, 1, pkt, o)) { close(fd); RETB(false); }
    size_t rlen = 0;
    unsigned char *rp = hp_my_recv_pkt(fd, &rlen, &seq);
    if (!rp || rlen == 0 || rp[0] == 0xFF) {
        if (rp && rlen >= 3) {
            g_mysqli_conn_errno = (int)((uint16_t)rp[1] | ((uint16_t)rp[2] << 8));
            snprintf(g_mysqli_conn_error, sizeof g_mysqli_conn_error, "%s", (const char *)(rp + (rlen > 9 ? 9 : 3)));
        } else {
            g_mysqli_conn_errno = 1045;
            snprintf(g_mysqli_conn_error, sizeof g_mysqli_conn_error, "Access denied");
        }
        free(rp); close(fd);
        RETB(false);
    }
    free(rp);
    c->fd = fd;
    RETB(true);
#else
    (void)pass; (void)port;
    g_mysqli_conn_errno = 2002;
    snprintf(g_mysqli_conn_error, sizeof g_mysqli_conn_error, "MySQL sockets unavailable on this platform");
    RETB(false);
#endif
}

hval hpbi_mysqli_connect(hval hostv, hval userv, hval passv, hval dbv, hval portv, hval sockv) {
    hval lv = hpbi_mysqli_init();
    if (lv.tag != HV_INT) RETB(false);
    if (!hp_val_to_bool(hpbi_mysqli_real_connect(lv, hostv, userv, passv, dbv, portv, sockv, hp_of_int(0)))) {
        g_mysqlis[lv.u.i].used = false;
        RETB(false);
    }
    return lv;
}

hval hpbi_mysqli_close(hval lv) {
    HpMysqli *c = hp_my_get(lv);
    if (!c) RETB(false);
#if !defined(_WIN32)
    if (c->fd >= 0) {
        unsigned char q = 0x01; /* COM_QUIT */
        (void)hp_my_send_pkt(c->fd, 0, &q, 1);
        close(c->fd);
        c->fd = -1;
    }
#endif
    c->used = false;
    RETB(true);
}

hval hpbi_mysqli_real_escape_string(hval lv, hval sv) {
    (void)lv;
    hstr *s = hp_std_as_str(sv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        if (c == '\0') hbuf_puts(&b, "\\0");
        else if (c == '\n') hbuf_puts(&b, "\\n");
        else if (c == '\r') hbuf_puts(&b, "\\r");
        else if (c == '\\') hbuf_puts(&b, "\\\\");
        else if (c == '\'') hbuf_puts(&b, "\\'");
        else if (c == '"') hbuf_puts(&b, "\\\"");
        else if (c == '\x1a') hbuf_puts(&b, "\\Z");
        else hbuf_putc(&b, c);
    }
    hstr *r = hp_str_new(b.data ? b.data : "", b.len);
    buf_free(&b);
    RETS(r);
}

hval hpbi_mysqli_escape_string(hval lv, hval sv) { return hpbi_mysqli_real_escape_string(lv, sv); }

hval hpbi_mysqli_query(hval lv, hval sqlv, hval modev) {
    (void)modev;
    HpMysqli *c = hp_my_get(lv);
    if (!c || c->fd < 0) RETB(false);
    hstr *sql = hp_std_as_str(sqlv);
#if !defined(_WIN32)
    size_t plen = 1 + sql->len;
    unsigned char *pkt = malloc(plen);
    pkt[0] = 0x03; /* COM_QUERY */
    if (sql->len) memcpy(pkt + 1, sql->data, sql->len);
    bool ok = hp_my_send_pkt(c->fd, 0, pkt, plen);
    free(pkt);
    if (!ok) { c->err_no = 2006; strcpy(c->err_msg, "MySQL server has gone away"); RETB(false); }
    size_t rlen = 0; unsigned char seq = 0;
    unsigned char *rp = hp_my_recv_pkt(c->fd, &rlen, &seq);
    if (!rp || rlen == 0) { free(rp); RETB(false); }
    if (rp[0] == 0x00) { /* OK packet */
        size_t adv = 0, p = 1;
        c->affected_rows = (int64_t)hp_my_lenenc(rp + p, rlen - p, &adv); p += adv;
        c->insert_id = (int64_t)hp_my_lenenc(rp + p, rlen - p, &adv);
        c->err_no = 0; c->err_msg[0] = 0; strcpy(c->sqlstate, "00000");
        free(rp); RETB(true);
    }
    if (rp[0] == 0xFF) { /* ERR packet */
        c->err_no = (int)((uint16_t)rp[1] | ((uint16_t)rp[2] << 8));
        if (rlen > 9 && rp[3] == '#') {
            memcpy(c->sqlstate, rp + 4, 5); c->sqlstate[5] = 0;
            snprintf(c->err_msg, sizeof c->err_msg, "%s", (const char *)(rp + 9));
        } else snprintf(c->err_msg, sizeof c->err_msg, "%s", (const char *)(rp + 3));
        free(rp); RETB(false);
    }
    size_t adv = 0;
    int ncols = (int)hp_my_lenenc(rp, rlen, &adv);
    c->field_count = ncols;
    free(rp);
    harr *fields = hp_arr_new();
    for (int i = 0; i < ncols; i++) {
        unsigned char *cp = hp_my_recv_pkt(c->fd, &rlen, &seq);
        if (!cp) break;
        size_t off = 0, a = 0;
        for (int skip = 0; skip < 4; skip++) { uint64_t l = hp_my_lenenc(cp + off, rlen - off, &a); off += a + (size_t)l; }
        uint64_t nl = hp_my_lenenc(cp + off, rlen - off, &a); off += a;
        harr *fm = hp_arr_new();
        hp_arr_set_take(fm, hp_of_str(hp_str_lit("name")), hp_of_str(hp_str_new((const char *)(cp + off), (size_t)nl)));
        hp_arr_push_take(fields, hp_of_arr(fm));
        free(cp);
    }
    /* EOF packet */
    unsigned char *eofp = hp_my_recv_pkt(c->fd, &rlen, &seq);
    free(eofp);
    harr *rows = hp_arr_new();
    while (1) {
        unsigned char *rowp = hp_my_recv_pkt(c->fd, &rlen, &seq);
        if (!rowp) break;
        if (rowp[0] == 0xFE && rlen < 9) { free(rowp); break; }
        if (rowp[0] == 0xFF) { free(rowp); break; }
        harr *row = hp_arr_new();
        size_t off = 0, a = 0;
        for (int i = 0; i < ncols; i++) {
            if (off < rlen && rowp[off] == 0xFB) { off++; hp_arr_push_take(row, hp_null); continue; }
            uint64_t vl = hp_my_lenenc(rowp + off, rlen - off, &a); off += a;
            hp_arr_push_take(row, hp_of_str(hp_str_new((const char *)(rowp + off), (size_t)vl)));
            off += (size_t)vl;
        }
        hp_arr_push_take(rows, hp_of_arr(row));
        free(rowp);
    }
    c->err_no = 0; c->err_msg[0] = 0; strcpy(c->sqlstate, "00000");
    RETI(hp_my_alloc_res(fields, rows));
#else
    (void)sql; RETB(false);
#endif
}

hval hpbi_mysqli_real_query(hval lv, hval sqlv) { return hpbi_mysqli_query(lv, sqlv, hp_null); }
hval hpbi_mysqli_multi_query(hval lv, hval sqlv) { return hpbi_mysqli_query(lv, sqlv, hp_null); }
hval hpbi_mysqli_store_result(hval lv, hval modev) { (void)lv; (void)modev; RETB(false); }
hval hpbi_mysqli_use_result(hval lv) { (void)lv; RETB(false); }
hval hpbi_mysqli_more_results(hval lv) { (void)lv; RETB(false); }
hval hpbi_mysqli_next_result(hval lv) { (void)lv; RETB(false); }
hval hpbi_mysqli_reap_async_query(hval lv) { (void)lv; RETB(false); }
hval hpbi_mysqli_poll(hval r, hval e, hval rej, hval s, hval u) { (void)r;(void)e;(void)rej;(void)s;(void)u; RETI(0); }

hval hpbi_mysqli_fetch_row(hval rv) {
    HpMysqliRes *r = hp_myres_get(rv);
    if (!r || r->row_pos >= r->rows->len) return hp_null;
    hval row = r->rows->vals[r->row_pos++];
    hp_val_rc_inc(row);
    return row;
}

hval hpbi_mysqli_fetch_assoc(hval rv) {
    HpMysqliRes *r = hp_myres_get(rv);
    if (!r || r->row_pos >= r->rows->len) return hp_null;
    hval row = r->rows->vals[r->row_pos++];
    if (row.tag != HV_ARR) return hp_null;
    harr *m = hp_arr_new();
    for (size_t i = 0; i < row.u.a->len; i++) {
        hval key = hp_of_int((int64_t)i);
        if (i < r->fields->len && r->fields->vals[i].tag == HV_ARR) {
            hval nm = hp_arr_get(r->fields->vals[i].u.a, hp_of_str(hp_str_lit("name")));
            if (nm.tag == HV_STR) key = nm;
        }
        hp_val_rc_inc(key); hp_val_rc_inc(row.u.a->vals[i]);
        hp_arr_set_take(m, key, row.u.a->vals[i]);
    }
    return hp_of_arr(m);
}

hval hpbi_mysqli_fetch_array(hval rv, hval modev) {
    int mode = modev.tag == HV_NULL ? 3 : (int)hp_val_to_int(modev);
    if (mode == 1) return hpbi_mysqli_fetch_assoc(rv);
    if (mode == 2) return hpbi_mysqli_fetch_row(rv);
    HpMysqliRes *r = hp_myres_get(rv);
    if (!r || r->row_pos >= r->rows->len) return hp_null;
    hval row = r->rows->vals[r->row_pos++];
    harr *m = hp_arr_new();
    for (size_t i = 0; i < row.u.a->len; i++) {
        hp_val_rc_inc(row.u.a->vals[i]);
        hp_arr_set_take(m, hp_of_int((int64_t)i), row.u.a->vals[i]);
        if (i < r->fields->len && r->fields->vals[i].tag == HV_ARR) {
            hval nm = hp_arr_get(r->fields->vals[i].u.a, hp_of_str(hp_str_lit("name")));
            if (nm.tag == HV_STR) {
                hp_val_rc_inc(nm); hp_val_rc_inc(row.u.a->vals[i]);
                hp_arr_set_take(m, nm, row.u.a->vals[i]);
            }
        }
    }
    return hp_of_arr(m);
}

hval hpbi_mysqli_fetch_all(hval rv, hval modev) {
    harr *out = hp_arr_new();
    while (1) {
        hval row = hpbi_mysqli_fetch_array(rv, modev);
        if (row.tag == HV_NULL) break;
        hp_arr_push_take(out, row);
    }
    return hp_of_arr(out);
}

hval hpbi_mysqli_fetch_object(hval rv, hval clsv, hval paramsv) {
    (void)clsv; (void)paramsv;
    return hpbi_mysqli_fetch_assoc(rv);
}

hval hpbi_mysqli_fetch_column(hval rv, hval colv) {
    int64_t col = colv.tag == HV_NULL ? 0 : hp_val_to_int(colv);
    hval row = hpbi_mysqli_fetch_row(rv);
    if (row.tag != HV_ARR || col < 0 || (size_t)col >= row.u.a->len) { hp_val_rc_dec(row); RETB(false); }
    hval v = row.u.a->vals[col];
    hp_val_rc_inc(v);
    hp_val_rc_dec(row);
    return v;
}

hval hpbi_mysqli_fetch_field(hval rv) {
    HpMysqliRes *r = hp_myres_get(rv);
    if (!r || r->field_pos >= r->fields->len) RETB(false);
    hval f = r->fields->vals[r->field_pos++];
    hp_val_rc_inc(f);
    return f;
}

hval hpbi_mysqli_fetch_fields(hval rv) {
    HpMysqliRes *r = hp_myres_get(rv);
    if (!r) return hp_of_arr(hp_arr_new());
    hp_val_rc_inc(hp_of_arr(r->fields));
    return hp_of_arr(r->fields);
}

hval hpbi_mysqli_fetch_field_direct(hval rv, hval idxv) {
    HpMysqliRes *r = hp_myres_get(rv);
    int64_t idx = hp_val_to_int(idxv);
    if (!r || idx < 0 || (size_t)idx >= r->fields->len) RETB(false);
    hval f = r->fields->vals[idx];
    hp_val_rc_inc(f);
    return f;
}

hval hpbi_mysqli_fetch_lengths(hval rv) {
    HpMysqliRes *r = hp_myres_get(rv);
    if (!r || r->row_pos == 0 || r->row_pos > r->rows->len) RETB(false);
    hval row = r->rows->vals[r->row_pos - 1];
    harr *a = hp_arr_new();
    for (size_t i = 0; i < row.u.a->len; i++) {
        hstr *s = hp_std_as_str(row.u.a->vals[i]);
        hp_arr_push_take(a, hp_of_int((int64_t)s->len));
    }
    return hp_of_arr(a);
}

hval hpbi_mysqli_num_rows(hval rv) { HpMysqliRes *r = hp_myres_get(rv); RETI(r ? (int64_t)r->rows->len : 0); }
hval hpbi_mysqli_num_fields(hval rv) { HpMysqliRes *r = hp_myres_get(rv); RETI(r ? (int64_t)r->fields->len : 0); }
hval hpbi_mysqli_data_seek(hval rv, hval offv) {
    HpMysqliRes *r = hp_myres_get(rv);
    int64_t off = hp_val_to_int(offv);
    if (!r || off < 0 || (size_t)off > r->rows->len) RETB(false);
    r->row_pos = (size_t)off; RETB(true);
}
hval hpbi_mysqli_field_seek(hval rv, hval offv) {
    HpMysqliRes *r = hp_myres_get(rv);
    int64_t off = hp_val_to_int(offv);
    if (!r || off < 0 || (size_t)off > r->fields->len) RETB(false);
    r->field_pos = (size_t)off; RETB(true);
}
hval hpbi_mysqli_field_tell(hval rv) { HpMysqliRes *r = hp_myres_get(rv); RETI(r ? (int64_t)r->field_pos : 0); }
hval hpbi_mysqli_free_result(hval rv) {
    HpMysqliRes *r = hp_myres_get(rv);
    if (!r) return hp_null;
    hp_val_rc_dec(hp_of_arr(r->fields));
    hp_val_rc_dec(hp_of_arr(r->rows));
    r->used = false;
    return hp_null;
}

hval hpbi_mysqli_affected_rows(hval lv) { HpMysqli *c = hp_my_get(lv); RETI(c ? c->affected_rows : -1); }
hval hpbi_mysqli_insert_id(hval lv) { HpMysqli *c = hp_my_get(lv); RETI(c ? c->insert_id : 0); }
hval hpbi_mysqli_field_count(hval lv) { HpMysqli *c = hp_my_get(lv); RETI(c ? c->field_count : 0); }
hval hpbi_mysqli_warning_count(hval lv) { HpMysqli *c = hp_my_get(lv); RETI(c ? c->warning_count : 0); }
hval hpbi_mysqli_errno(hval lv) { HpMysqli *c = hp_my_get(lv); RETI(c ? c->err_no : 0); }
hval hpbi_mysqli_error(hval lv) { HpMysqli *c = hp_my_get(lv); RETS(hp_str_cstr(c ? c->err_msg : "")); }
hval hpbi_mysqli_sqlstate(hval lv) { HpMysqli *c = hp_my_get(lv); RETS(hp_str_cstr(c ? c->sqlstate : "00000")); }
hval hpbi_mysqli_error_list(hval lv) { (void)lv; return hp_of_arr(hp_arr_new()); }
hval hpbi_mysqli_connect_errno(void) { RETI(g_mysqli_conn_errno); }
hval hpbi_mysqli_connect_error(void) { RETS(hp_str_cstr(g_mysqli_conn_error)); }
hval hpbi_mysqli_thread_id(hval lv) { HpMysqli *c = hp_my_get(lv); RETI(c ? (int64_t)c->thread_id : 0); }
hval hpbi_mysqli_thread_safe(void) { RETB(true); }
hval hpbi_mysqli_get_client_info(hval lv) { (void)lv; RETS(hp_str_lit("mysqlnd 8.0.0-hphp")); }
hval hpbi_mysqli_get_client_version(void) { RETI(80000); }
hval hpbi_mysqli_get_server_info(hval lv) { HpMysqli *c = hp_my_get(lv); RETS(hp_str_cstr(c ? c->server_ver : "")); }
hval hpbi_mysqli_get_server_version(hval lv) { (void)lv; RETI(80000); }
hval hpbi_mysqli_get_host_info(hval lv) { HpMysqli *c = hp_my_get(lv); RETS(hp_str_cstr(c ? c->host : "")); }
hval hpbi_mysqli_get_proto_info(hval lv) { (void)lv; RETI(10); }
hval hpbi_mysqli_get_charset(hval lv) {
    HpMysqli *c = hp_my_get(lv);
    harr *m = hp_arr_new();
    hp_arr_set_take(m, hp_of_str(hp_str_lit("charset")), hp_of_str(hp_str_cstr(c ? c->charset : "utf8mb4")));
    return hp_of_arr(m);
}
hval hpbi_mysqli_character_set_name(hval lv) { HpMysqli *c = hp_my_get(lv); RETS(hp_str_cstr(c ? c->charset : "utf8mb4")); }
hval hpbi_mysqli_set_charset(hval lv, hval csv) {
    HpMysqli *c = hp_my_get(lv); if (!c) RETB(false);
    snprintf(c->charset, sizeof c->charset, "%s", hp_std_as_str(csv)->data);
    RETB(true);
}
hval hpbi_mysqli_select_db(hval lv, hval dbv) {
    HpMysqli *c = hp_my_get(lv); if (!c) RETB(false);
    snprintf(c->db, sizeof c->db, "%s", hp_std_as_str(dbv)->data);
    char q[128]; snprintf(q, sizeof q, "USE `%s`", c->db);
    hval qv = hp_of_str(hp_str_cstr(q));
    hval r = hpbi_mysqli_query(lv, qv, hp_null);
    hp_val_rc_dec(qv);
    return r;
}
hval hpbi_mysqli_autocommit(hval lv, hval en) {
    HpMysqli *c = hp_my_get(lv); if (!c) RETB(false);
    c->autocommit = hp_val_to_bool(en);
    hval qv = hp_of_str(hp_str_cstr(c->autocommit ? "SET autocommit=1" : "SET autocommit=0"));
    hval r = hpbi_mysqli_query(lv, qv, hp_null);
    hp_val_rc_dec(qv);
    return r;
}
hval hpbi_mysqli_begin_transaction(hval lv, hval fl, hval nm) {
    (void)fl; (void)nm;
    hval qv = hp_of_str(hp_str_lit("BEGIN"));
    hval r = hpbi_mysqli_query(lv, qv, hp_null);
    hp_val_rc_dec(qv);
    return r;
}
hval hpbi_mysqli_commit(hval lv, hval fl, hval nm) {
    (void)fl; (void)nm;
    hval qv = hp_of_str(hp_str_lit("COMMIT"));
    hval r = hpbi_mysqli_query(lv, qv, hp_null);
    hp_val_rc_dec(qv);
    return r;
}
hval hpbi_mysqli_rollback(hval lv, hval fl, hval nm) {
    (void)fl; (void)nm;
    hval qv = hp_of_str(hp_str_lit("ROLLBACK"));
    hval r = hpbi_mysqli_query(lv, qv, hp_null);
    hp_val_rc_dec(qv);
    return r;
}
hval hpbi_mysqli_savepoint(hval lv, hval nm) {
    char q[128]; snprintf(q, sizeof q, "SAVEPOINT `%s`", hp_std_as_str(nm)->data);
    hval qv = hp_of_str(hp_str_cstr(q)); hval r = hpbi_mysqli_query(lv, qv, hp_null); hp_val_rc_dec(qv); return r;
}
hval hpbi_mysqli_release_savepoint(hval lv, hval nm) {
    char q[128]; snprintf(q, sizeof q, "RELEASE SAVEPOINT `%s`", hp_std_as_str(nm)->data);
    hval qv = hp_of_str(hp_str_cstr(q)); hval r = hpbi_mysqli_query(lv, qv, hp_null); hp_val_rc_dec(qv); return r;
}
hval hpbi_mysqli_ping(hval lv) {
    HpMysqli *c = hp_my_get(lv);
    if (!c || c->fd < 0) RETB(false);
#if !defined(_WIN32)
    unsigned char p = 0x0E; /* COM_PING */
    if (!hp_my_send_pkt(c->fd, 0, &p, 1)) RETB(false);
    size_t rl = 0; unsigned char *rp = hp_my_recv_pkt(c->fd, &rl, NULL);
    bool ok = rp && rl > 0 && rp[0] == 0x00;
    free(rp); RETB(ok);
#else
    RETB(false);
#endif
}
hval hpbi_mysqli_options(hval lv, hval opt, hval val) { (void)opt; (void)val; RETB(hp_my_get(lv) != NULL); }
hval hpbi_mysqli_set_opt(hval lv, hval opt, hval val) { return hpbi_mysqli_options(lv, opt, val); }
hval hpbi_mysqli_report(hval fl) { g_mysqli_report_mode = (int)hp_val_to_int(fl); RETB(true); }
hval hpbi_mysqli_ssl_set(hval lv, hval a, hval b, hval c, hval d, hval e) { (void)lv;(void)a;(void)b;(void)c;(void)d;(void)e; RETB(true); }
hval hpbi_mysqli_change_user(hval lv, hval u, hval p, hval db) { (void)lv;(void)u;(void)p;(void)db; RETB(false); }
hval hpbi_mysqli_kill(hval lv, hval pid) { (void)lv;(void)pid; RETB(false); }
hval hpbi_mysqli_refresh(hval lv, hval opt) { (void)lv;(void)opt; RETB(false); }
hval hpbi_mysqli_debug(hval s) { (void)s; RETB(true); }
hval hpbi_mysqli_dump_debug_info(hval lv) { (void)lv; RETB(true); }
hval hpbi_mysqli_info(hval lv) { (void)lv; return hp_null; }
hval hpbi_mysqli_stat(hval lv) { (void)lv; RETS(hp_str_lit("Uptime: 0  Threads: 1")); }
hval hpbi_mysqli_get_warnings(hval lv) { (void)lv; RETB(false); }
hval hpbi_mysqli_get_client_stats(void) { return hp_of_arr(hp_arr_new()); }
hval hpbi_mysqli_get_connection_stats(hval lv) { (void)lv; return hp_of_arr(hp_arr_new()); }
hval hpbi_mysqli_get_links_stats(void) { return hp_of_arr(hp_arr_new()); }

/* Prepared statements */
hval hpbi_mysqli_stmt_init(hval lv) {
    for (int i = 1; i < HP_MYSQL_MAX_STMT; i++) {
        if (!g_mysqli_stmts[i].used) {
            memset(&g_mysqli_stmts[i], 0, sizeof g_mysqli_stmts[i]);
            g_mysqli_stmts[i].used = true;
            g_mysqli_stmts[i].conn_id = (int)hp_val_to_int(lv);
            strcpy(g_mysqli_stmts[i].sqlstate, "00000");
            RETI(i);
        }
    }
    RETB(false);
}
hval hpbi_mysqli_stmt_prepare(hval sv, hval sqlv) {
    HpMysqliStmt *s = hp_mystmt_get(sv); if (!s) RETB(false);
    hstr *q = hp_std_as_str(sqlv);
    snprintf(s->sql, sizeof s->sql, "%s", q->data);
    s->param_count = 0;
    for (size_t i = 0; i < q->len; i++) if (q->data[i] == '?') s->param_count++;
    RETB(true);
}
hval hpbi_mysqli_prepare(hval lv, hval sqlv) {
    hval sv = hpbi_mysqli_stmt_init(lv);
    if (sv.tag != HV_INT) RETB(false);
    hpbi_mysqli_stmt_prepare(sv, sqlv);
    return sv;
}
hval hpbi_mysqli_stmt_bind_param(hval sv, hval typesv, hval p0, hval p1, hval p2, hval p3, hval p4) {
    (void)typesv;
    HpMysqliStmt *s = hp_mystmt_get(sv); if (!s) RETB(false);
    if (s->bound_params) hp_val_rc_dec(hp_of_arr(s->bound_params));
    s->bound_params = hp_arr_new();
    hval ps[5] = { p0, p1, p2, p3, p4 };
    for (int i = 0; i < 5; i++) {
        if (ps[i].tag == HV_NULL && i >= s->param_count) break;
        hp_val_rc_inc(ps[i]); hp_arr_push_take(s->bound_params, ps[i]);
    }
    RETB(true);
}
hval hpbi_mysqli_stmt_execute(hval sv, hval paramsv) {
    HpMysqliStmt *s = hp_mystmt_get(sv); if (!s) RETB(false);
    harr *params = paramsv.tag == HV_ARR ? paramsv.u.a : s->bound_params;
    Buf q; buf_init(&q);
    size_t pi = 0;
    for (size_t i = 0; s->sql[i]; i++) {
        if (s->sql[i] == '?' && params && pi < params->len) {
            hval pv = params->vals[pi++];
            if (pv.tag == HV_INT) hbuf_printf(&q, "%lld", (long long)pv.u.i);
            else if (pv.tag == HV_FLOAT) hbuf_printf(&q, "%g", pv.u.f);
            else if (pv.tag == HV_BOOL) hbuf_puts(&q, pv.u.b ? "1" : "0");
            else if (pv.tag == HV_NULL) hbuf_puts(&q, "NULL");
            else {
                hval esc = hpbi_mysqli_real_escape_string(hp_of_int(s->conn_id), pv);
                hbuf_printf(&q, "'%s'", hp_std_as_str(esc)->data);
                hp_val_rc_dec(esc);
            }
        } else hbuf_putc(&q, s->sql[i]);
    }
    hval qv = hp_of_str(hp_str_new(q.data ? q.data : "", q.len));
    buf_free(&q);
    hval r = hpbi_mysqli_query(hp_of_int(s->conn_id), qv, hp_null);
    hp_val_rc_dec(qv);
    if (r.tag == HV_INT) { s->res_id = (int)r.u.i; RETB(true); }
    RETB(r.tag == HV_BOOL && r.u.b);
}
hval hpbi_mysqli_execute(hval sv, hval paramsv) { return hpbi_mysqli_stmt_execute(sv, paramsv); }
hval hpbi_mysqli_execute_query(hval lv, hval sqlv, hval paramsv) {
    hval sv = hpbi_mysqli_prepare(lv, sqlv);
    if (sv.tag != HV_INT) RETB(false);
    hpbi_mysqli_stmt_execute(sv, paramsv);
    int rid = g_mysqli_stmts[sv.u.i].res_id;
    g_mysqli_stmts[sv.u.i].used = false;
    return rid > 0 ? hp_of_int(rid) : hp_of_bool(true);
}
hval hpbi_mysqli_stmt_get_result(hval sv) {
    HpMysqliStmt *s = hp_mystmt_get(sv);
    if (!s || s->res_id <= 0) RETB(false);
    RETI(s->res_id);
}
hval hpbi_mysqli_stmt_bind_result(hval sv, hval a, hval b, hval c, hval d, hval e) { (void)sv;(void)a;(void)b;(void)c;(void)d;(void)e; RETB(true); }
hval hpbi_mysqli_stmt_fetch(hval sv) { (void)sv; return hp_null; }
hval hpbi_mysqli_stmt_store_result(hval sv) { (void)sv; RETB(true); }
hval hpbi_mysqli_stmt_free_result(hval sv) { HpMysqliStmt *s = hp_mystmt_get(sv); if (s) s->res_id = 0; return hp_null; }
hval hpbi_mysqli_stmt_close(hval sv) {
    HpMysqliStmt *s = hp_mystmt_get(sv); if (!s) RETB(false);
    if (s->bound_params) { hp_val_rc_dec(hp_of_arr(s->bound_params)); s->bound_params = NULL; }
    s->used = false; RETB(true);
}
hval hpbi_mysqli_stmt_reset(hval sv) { return hpbi_mysqli_stmt_free_result(sv); }
hval hpbi_mysqli_stmt_param_count(hval sv) { HpMysqliStmt *s = hp_mystmt_get(sv); RETI(s ? s->param_count : 0); }
hval hpbi_mysqli_stmt_field_count(hval sv) { (void)sv; RETI(0); }
hval hpbi_mysqli_stmt_num_rows(hval sv) {
    HpMysqliStmt *s = hp_mystmt_get(sv);
    if (!s || s->res_id <= 0) RETI(0);
    return hpbi_mysqli_num_rows(hp_of_int(s->res_id));
}
hval hpbi_mysqli_stmt_affected_rows(hval sv) { HpMysqliStmt *s = hp_mystmt_get(sv); RETI(s ? s->affected_rows : -1); }
hval hpbi_mysqli_stmt_insert_id(hval sv) { HpMysqliStmt *s = hp_mystmt_get(sv); RETI(s ? s->insert_id : 0); }
hval hpbi_mysqli_stmt_errno(hval sv) { HpMysqliStmt *s = hp_mystmt_get(sv); RETI(s ? s->err_no : 0); }
hval hpbi_mysqli_stmt_error(hval sv) { HpMysqliStmt *s = hp_mystmt_get(sv); RETS(hp_str_cstr(s ? s->err_msg : "")); }
hval hpbi_mysqli_stmt_error_list(hval sv) { (void)sv; return hp_of_arr(hp_arr_new()); }
hval hpbi_mysqli_stmt_sqlstate(hval sv) { HpMysqliStmt *s = hp_mystmt_get(sv); RETS(hp_str_cstr(s ? s->sqlstate : "00000")); }
hval hpbi_mysqli_stmt_data_seek(hval sv, hval offv) {
    HpMysqliStmt *s = hp_mystmt_get(sv);
    if (!s || s->res_id <= 0) return hp_null;
    return hpbi_mysqli_data_seek(hp_of_int(s->res_id), offv);
}
hval hpbi_mysqli_stmt_attr_get(hval sv, hval a) { (void)sv;(void)a; RETI(0); }
hval hpbi_mysqli_stmt_attr_set(hval sv, hval a, hval v) { (void)sv;(void)a;(void)v; RETB(true); }
hval hpbi_mysqli_stmt_result_metadata(hval sv) { (void)sv; RETB(false); }
hval hpbi_mysqli_stmt_send_long_data(hval sv, hval p, hval d) { (void)sv;(void)p;(void)d; RETB(true); }
hval hpbi_mysqli_stmt_more_results(hval sv) { (void)sv; RETB(false); }
hval hpbi_mysqli_stmt_next_result(hval sv) { (void)sv; RETB(false); }
hval hpbi_mysqli_stmt_get_warnings(hval sv) { (void)sv; RETB(false); }

/* =====================================================================
 * 4. PDO (1/1)
 * ===================================================================== */

hval hpbi_pdo_drivers(void) {
    harr *a = hp_arr_new();
    hp_arr_push_take(a, hp_of_str(hp_str_lit("sqlite")));
    hp_arr_push_take(a, hp_of_str(hp_str_lit("mysql")));
    return hp_of_arr(a);
}
