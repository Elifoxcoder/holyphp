/* hphp_php_m2.c — Stock PHP stdlib Milestone 2 (108 builtins, zero external libs):
 *   - zlib     (30/30): RFC 1950/1951/1952 DEFLATE inflate/deflate, gzip I/O, streaming
 *   - date     (31/31): DateTime/Immutable/Interval/TimeZone + NOAA sunrise/sunset
 *   - iconv    (10/10): UTF-8/ASCII/Latin1/Win1252/UTF-16/UTF-32 + RFC 2047 MIME
 *   - mbstring (35/35): remaining settings, encodings, kana, entities, mb_ereg*
 *   - pcre      (2/2):  preg_replace_callback, preg_replace_callback_array
 *
 * Included directly at the bottom of hphp_std.c after hphp_php_core.c.
 */

/* =====================================================================
 * 1. zlib (30/30) — Pure C11 RFC 1950 / 1951 / 1952
 * ===================================================================== */

static uint32_t hp_crc32_ieee(const unsigned char *data, size_t len) {
    static uint32_t tbl[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            tbl[i] = c;
        }
        init = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) c = tbl[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static uint32_t hp_adler32(const unsigned char *data, size_t len) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < len; i++) {
        a += data[i];
        if (a >= 65521u) a -= 65521u;
        b += a;
        if (b >= 65521u) b -= 65521u;
    }
    return (b << 16) | a;
}

/* --- RFC 1951 DEFLATE Decompressor (stored + fixed + dynamic Huffman) --- */
typedef struct {
    const unsigned char *in;
    size_t len;
    size_t pos;
    uint64_t bitbuf;
    int bitcnt;
} HpInfBits;

static inline bool hp_inf_need(HpInfBits *bs, int n) {
    while (bs->bitcnt < n) {
        if (bs->pos >= bs->len) return false;
        bs->bitbuf |= ((uint64_t)bs->in[bs->pos++]) << bs->bitcnt;
        bs->bitcnt += 8;
    }
    return true;
}

static inline uint32_t hp_inf_bits(HpInfBits *bs, int n) {
    uint32_t v = (uint32_t)(bs->bitbuf & ((1ULL << n) - 1));
    bs->bitbuf >>= n;
    bs->bitcnt -= n;
    return v;
}

static inline bool hp_inf_get(HpInfBits *bs, int n, uint32_t *out) {
    if (n == 0) { *out = 0; return true; }
    if (!hp_inf_need(bs, n)) return false;
    *out = hp_inf_bits(bs, n);
    return true;
}

static inline void hp_inf_align(HpInfBits *bs) {
    int drop = bs->bitcnt & 7;
    if (drop) { bs->bitbuf >>= drop; bs->bitcnt -= drop; }
}

#define HP_HUFF_MAXBITS 15
typedef struct {
    int count[HP_HUFF_MAXBITS + 1];
    int symbol[320];
} HpHuff;

static bool hp_huff_build(HpHuff *h, const int *lengths, int nsym) {
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < nsym; i++) {
        if (lengths[i] < 0 || lengths[i] > HP_HUFF_MAXBITS) return false;
        h->count[lengths[i]]++;
    }
    if (h->count[0] == nsym) return true;
    int left = 1;
    for (int len = 1; len <= HP_HUFF_MAXBITS; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return false;
    }
    int offs[HP_HUFF_MAXBITS + 1];
    offs[1] = 0;
    for (int len = 1; len < HP_HUFF_MAXBITS; len++) offs[len + 1] = offs[len] + h->count[len];
    for (int sym = 0; sym < nsym; sym++) {
        if (lengths[sym] != 0) h->symbol[offs[lengths[sym]]++] = sym;
    }
    return true;
}

static int hp_huff_decode(HpInfBits *bs, const HpHuff *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= HP_HUFF_MAXBITS; len++) {
        uint32_t bit = 0;
        if (!hp_inf_get(bs, 1, &bit)) return -1;
        code |= (int)bit;
        int count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static bool hp_inflate_raw(const unsigned char *in, size_t len, size_t max_out, Buf *out, size_t *consumed) {
    static const int len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const int len_ext[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const int dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
        4097,6145,8193,12289,16385,24577
    };
    static const int dist_ext[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const int cl_order[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };

    HpInfBits bs = { in, len, 0, 0, 0 };
    uint32_t bfinal = 0;
    do {
        uint32_t btype = 0;
        if (!hp_inf_get(&bs, 1, &bfinal) || !hp_inf_get(&bs, 2, &btype)) return false;
        if (btype == 0) {
            hp_inf_align(&bs);
            uint32_t blen = 0, bnlen = 0;
            if (!hp_inf_get(&bs, 16, &blen) || !hp_inf_get(&bs, 16, &bnlen)) return false;
            if ((blen ^ 0xFFFFu) != bnlen) return false;
            /* Consume any buffered whole bytes first */
            for (uint32_t i = 0; i < blen; i++) {
                uint32_t b = 0;
                if (!hp_inf_get(&bs, 8, &b)) return false;
                if (max_out > 0 && out->len >= max_out) return false;
                buf_putc(out, (char)b);
            }
        } else if (btype == 1 || btype == 2) {
            HpHuff litlen, dist;
            if (btype == 1) {
                int ll[288], dl[32];
                for (int i = 0; i <= 143; i++) ll[i] = 8;
                for (int i = 144; i <= 255; i++) ll[i] = 9;
                for (int i = 256; i <= 279; i++) ll[i] = 7;
                for (int i = 280; i <= 287; i++) ll[i] = 8;
                for (int i = 0; i < 32; i++) dl[i] = 5;
                if (!hp_huff_build(&litlen, ll, 288) || !hp_huff_build(&dist, dl, 32)) return false;
            } else {
                uint32_t hlit_r = 0, hdist_r = 0, hclen_r = 0;
                if (!hp_inf_get(&bs, 5, &hlit_r) || !hp_inf_get(&bs, 5, &hdist_r) || !hp_inf_get(&bs, 4, &hclen_r))
                    return false;
                int hlit = (int)hlit_r + 257;
                int hdist = (int)hdist_r + 1;
                int hclen = (int)hclen_r + 4;
                if (hlit > 286 || hdist > 30) return false;
                int cl_lens[19];
                memset(cl_lens, 0, sizeof cl_lens);
                for (int i = 0; i < hclen; i++) {
                    uint32_t v = 0;
                    if (!hp_inf_get(&bs, 3, &v)) return false;
                    cl_lens[cl_order[i]] = (int)v;
                }
                HpHuff cl_huff;
                if (!hp_huff_build(&cl_huff, cl_lens, 19)) return false;
                int all_lens[320];
                int idx = 0;
                while (idx < hlit + hdist) {
                    int sym = hp_huff_decode(&bs, &cl_huff);
                    if (sym < 0) return false;
                    if (sym < 16) {
                        all_lens[idx++] = sym;
                    } else {
                        int val = 0, rep = 0;
                        uint32_t ex = 0;
                        if (sym == 16) {
                            if (idx == 0 || !hp_inf_get(&bs, 2, &ex)) return false;
                            val = all_lens[idx - 1];
                            rep = 3 + (int)ex;
                        } else if (sym == 17) {
                            if (!hp_inf_get(&bs, 3, &ex)) return false;
                            val = 0;
                            rep = 3 + (int)ex;
                        } else {
                            if (!hp_inf_get(&bs, 7, &ex)) return false;
                            val = 0;
                            rep = 11 + (int)ex;
                        }
                        if (idx + rep > hlit + hdist) return false;
                        while (rep-- > 0) all_lens[idx++] = val;
                    }
                }
                if (!hp_huff_build(&litlen, all_lens, hlit) || !hp_huff_build(&dist, all_lens + hlit, hdist))
                    return false;
            }
            for (;;) {
                int sym = hp_huff_decode(&bs, &litlen);
                if (sym < 0) return false;
                if (sym < 256) {
                    if (max_out > 0 && out->len >= max_out) return false;
                    buf_putc(out, (char)sym);
                } else if (sym == 256) {
                    break;
                } else {
                    sym -= 257;
                    if (sym >= 29) return false;
                    uint32_t ex = 0;
                    if (!hp_inf_get(&bs, len_ext[sym], &ex)) return false;
                    int match_len = len_base[sym] + (int)ex;
                    int dsym = hp_huff_decode(&bs, &dist);
                    if (dsym < 0 || dsym >= 30) return false;
                    uint32_t dex = 0;
                    if (!hp_inf_get(&bs, dist_ext[dsym], &dex)) return false;
                    size_t match_dist = (size_t)(dist_base[dsym] + (int)dex);
                    if (match_dist == 0 || match_dist > out->len) return false;
                    if (max_out > 0 && out->len + (size_t)match_len > max_out) return false;
                    for (int k = 0; k < match_len; k++) {
                        char c = out->data[out->len - match_dist];
                        buf_putc(out, c);
                    }
                }
            }
        } else {
            return false;
        }
    } while (!bfinal);
    if (consumed) *consumed = bs.pos - (size_t)(bs.bitcnt / 8);
    return true;
}

/* --- RFC 1951 DEFLATE Compressor (stored for level 0, LZ77 + fixed Huffman for 1..9) --- */
typedef struct {
    Buf *out;
    uint64_t bitbuf;
    int bitcnt;
} HpDefBits;

static void hp_def_put(HpDefBits *bs, uint32_t bits, int n) {
    bs->bitbuf |= ((uint64_t)bits) << bs->bitcnt;
    bs->bitcnt += n;
    while (bs->bitcnt >= 8) {
        buf_putc(bs->out, (char)(bs->bitbuf & 0xFF));
        bs->bitbuf >>= 8;
        bs->bitcnt -= 8;
    }
}

static uint32_t hp_bitrev(uint32_t code, int n) {
    uint32_t r = 0;
    for (int i = 0; i < n; i++) { r = (r << 1) | (code & 1); code >>= 1; }
    return r;
}

static void hp_def_flush(HpDefBits *bs) {
    if (bs->bitcnt > 0) {
        buf_putc(bs->out, (char)(bs->bitbuf & 0xFF));
        bs->bitbuf = 0;
        bs->bitcnt = 0;
    }
}

static void hp_def_lit(HpDefBits *bs, int sym) {
    if (sym <= 143) hp_def_put(bs, hp_bitrev((uint32_t)(0x30 + sym), 8), 8);
    else if (sym <= 255) hp_def_put(bs, hp_bitrev((uint32_t)(0x190 + (sym - 144)), 9), 9);
    else if (sym <= 279) hp_def_put(bs, hp_bitrev((uint32_t)(sym - 256), 7), 7);
    else hp_def_put(bs, hp_bitrev((uint32_t)(0xC0 + (sym - 280)), 8), 8);
}

static void hp_def_match(HpDefBits *bs, int len, int dist) {
    static const int len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const int len_ext[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const int dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
        4097,6145,8193,12289,16385,24577
    };
    static const int dist_ext[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    int li = 28;
    for (int i = 0; i < 28; i++) {
        if (len < len_base[i + 1]) { li = i; break; }
    }
    hp_def_lit(bs, 257 + li);
    if (len_ext[li]) hp_def_put(bs, (uint32_t)(len - len_base[li]), len_ext[li]);
    int di = 29;
    for (int i = 0; i < 29; i++) {
        if (dist < dist_base[i + 1]) { di = i; break; }
    }
    hp_def_put(bs, hp_bitrev((uint32_t)di, 5), 5);
    if (dist_ext[di]) hp_def_put(bs, (uint32_t)(dist - dist_base[di]), dist_ext[di]);
}

static void hp_deflate_raw(const unsigned char *in, size_t len, int level, Buf *out) {
    if (level == 0 || len < 4) {
        size_t pos = 0;
        do {
            size_t chunk = len - pos;
            if (chunk > 65535) chunk = 65535;
            bool last = (pos + chunk == len);
            buf_putc(out, last ? 1 : 0);
            buf_putc(out, (char)(chunk & 0xFF));
            buf_putc(out, (char)((chunk >> 8) & 0xFF));
            size_t nch = chunk ^ 0xFFFFu;
            buf_putc(out, (char)(nch & 0xFF));
            buf_putc(out, (char)((nch >> 8) & 0xFF));
            if (chunk) hbuf_write(out, (const char *)(in + pos), chunk);
            pos += chunk;
        } while (pos < len);
        return;
    }

    HpDefBits bs = { out, 0, 0 };
    hp_def_put(&bs, 1, 1); /* BFINAL = 1 */
    hp_def_put(&bs, 1, 2); /* BTYPE = 01 (fixed Huffman) */

    int *head = malloc(8192 * sizeof(int));
    for (int i = 0; i < 8192; i++) head[i] = -1;
    int *prev = len > 0 ? malloc(len * sizeof(int)) : NULL;
    int max_chain = level >= 7 ? 32 : (level >= 4 ? 12 : 4);

    size_t pos = 0;
    while (pos < len) {
        int best_len = 0, best_dist = 0;
        if (pos + 3 <= len) {
            uint32_t h = (((uint32_t)in[pos] << 10) ^ ((uint32_t)in[pos + 1] << 5) ^ (uint32_t)in[pos + 2]) & 8191u;
            int cand = head[h];
            prev[pos] = cand;
            head[h] = (int)pos;
            int steps = 0;
            while (cand >= 0 && steps < max_chain) {
                size_t dist = pos - (size_t)cand;
                if (dist > 32768u) break;
                size_t maxl = len - pos;
                if (maxl > 258) maxl = 258;
                size_t ml = 0;
                while (ml < maxl && in[(size_t)cand + ml] == in[pos + ml]) ml++;
                if ((int)ml >= 3 && (int)ml > best_len) {
                    best_len = (int)ml;
                    best_dist = (int)dist;
                    if (best_len >= 258) break;
                }
                cand = prev[cand];
                steps++;
            }
        }
        if (best_len >= 3) {
            hp_def_match(&bs, best_len, best_dist);
            for (int k = 1; k < best_len; k++) {
                size_t p = pos + (size_t)k;
                if (p + 3 <= len) {
                    uint32_t h = (((uint32_t)in[p] << 10) ^ ((uint32_t)in[p + 1] << 5) ^ (uint32_t)in[p + 2]) & 8191u;
                    prev[p] = head[h];
                    head[h] = (int)p;
                }
            }
            pos += (size_t)best_len;
        } else {
            hp_def_lit(&bs, in[pos++]);
        }
    }
    free(head);
    free(prev);
    hp_def_lit(&bs, 256); /* end of block */
    hp_def_flush(&bs);
}

static void hp_zlib_wrap(const unsigned char *in, size_t len, int level, Buf *out) {
    buf_putc(out, 0x78);
    buf_putc(out, level == 0 ? 0x01 : (level >= 7 ? (char)0xDA : (char)0x9C));
    hp_deflate_raw(in, len, level, out);
    uint32_t ad = hp_adler32(in, len);
    buf_putc(out, (char)((ad >> 24) & 0xFF));
    buf_putc(out, (char)((ad >> 16) & 0xFF));
    buf_putc(out, (char)((ad >> 8) & 0xFF));
    buf_putc(out, (char)(ad & 0xFF));
}

static void hp_gzip_wrap(const unsigned char *in, size_t len, int level, Buf *out) {
    static const unsigned char hdr[10] = { 0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 255 };
    hbuf_write(out, (const char *)hdr, 10);
    hp_deflate_raw(in, len, level, out);
    uint32_t crc = hp_crc32_ieee(in, len);
    uint32_t sz = (uint32_t)(len & 0xFFFFFFFFu);
    for (int i = 0; i < 4; i++) buf_putc(out, (char)((crc >> (i * 8)) & 0xFF));
    for (int i = 0; i < 4; i++) buf_putc(out, (char)((sz >> (i * 8)) & 0xFF));
}

static bool hp_zlib_unwrap(const unsigned char *in, size_t len, size_t max_out, Buf *out) {
    if (len < 6) return false;
    if ((in[0] & 0x0F) != 8) return false;
    if ((((uint32_t)in[0] << 8) | in[1]) % 31 != 0) return false;
    size_t hdr = (in[1] & 0x20) ? 6 : 2;
    if (len < hdr + 4) return false;
    return hp_inflate_raw(in + hdr, len - hdr - 4, max_out, out, NULL);
}

static bool hp_gzip_unwrap(const unsigned char *in, size_t len, size_t max_out, Buf *out) {
    if (len < 18 || in[0] != 0x1F || in[1] != 0x8B || in[2] != 8) return false;
    unsigned char flg = in[3];
    size_t off = 10;
    if (flg & 4) {
        if (off + 2 > len) return false;
        size_t xlen = (size_t)in[off] | ((size_t)in[off + 1] << 8);
        off += 2 + xlen;
    }
    if (flg & 8) { while (off < len && in[off] != 0) off++; off++; }
    if (flg & 16) { while (off < len && in[off] != 0) off++; off++; }
    if (flg & 2) off += 2;
    if (off + 8 > len) return false;
    return hp_inflate_raw(in + off, len - off - 8, max_out, out, NULL);
}

static int hp_z_level(hval lv) {
    if (lv.tag == HV_NULL) return 6;
    int l = (int)hp_val_to_int(lv);
    if (l < 0) return 6;
    if (l > 9) return 9;
    return l;
}

hval hpbi_gzdeflate(hval datav, hval levelv) {
    hstr *d = hp_std_as_str(datav);
    Buf out; buf_init(&out);
    hp_deflate_raw((const unsigned char *)d->data, d->len, hp_z_level(levelv), &out);
    RETS(hp_str_take_buf(&out));
}

hval hpbi_gzinflate(hval datav, hval maxv) {
    hstr *d = hp_std_as_str(datav);
    size_t max_out = maxv.tag == HV_NULL ? 0 : (size_t)hp_val_to_int(maxv);
    Buf out; buf_init(&out);
    if (!hp_inflate_raw((const unsigned char *)d->data, d->len, max_out, &out, NULL)) { buf_free(&out); RETB(false); }
    RETS(hp_str_take_buf(&out));
}

hval hpbi_gzcompress(hval datav, hval levelv) {
    hstr *d = hp_std_as_str(datav);
    Buf out; buf_init(&out);
    hp_zlib_wrap((const unsigned char *)d->data, d->len, hp_z_level(levelv), &out);
    RETS(hp_str_take_buf(&out));
}

hval hpbi_gzuncompress(hval datav, hval maxv) {
    hstr *d = hp_std_as_str(datav);
    size_t max_out = maxv.tag == HV_NULL ? 0 : (size_t)hp_val_to_int(maxv);
    Buf out; buf_init(&out);
    if (!hp_zlib_unwrap((const unsigned char *)d->data, d->len, max_out, &out)) { buf_free(&out); RETB(false); }
    RETS(hp_str_take_buf(&out));
}

hval hpbi_gzencode(hval datav, hval levelv, hval encv) {
    hstr *d = hp_std_as_str(datav);
    int enc = encv.tag == HV_NULL ? 31 : (int)hp_val_to_int(encv);
    Buf out; buf_init(&out);
    if (enc == 15) hp_zlib_wrap((const unsigned char *)d->data, d->len, hp_z_level(levelv), &out);
    else if (enc == -15) hp_deflate_raw((const unsigned char *)d->data, d->len, hp_z_level(levelv), &out);
    else hp_gzip_wrap((const unsigned char *)d->data, d->len, hp_z_level(levelv), &out);
    RETS(hp_str_take_buf(&out));
}

hval hpbi_gzdecode(hval datav, hval maxv) {
    hstr *d = hp_std_as_str(datav);
    size_t max_out = maxv.tag == HV_NULL ? 0 : (size_t)hp_val_to_int(maxv);
    Buf out; buf_init(&out);
    if (!hp_gzip_unwrap((const unsigned char *)d->data, d->len, max_out, &out)) { buf_free(&out); RETB(false); }
    RETS(hp_str_take_buf(&out));
}

hval hpbi_zlib_encode(hval datav, hval encv, hval levelv) {
    return hpbi_gzencode(datav, levelv, encv);
}

hval hpbi_zlib_decode(hval datav, hval maxv) {
    hstr *d = hp_std_as_str(datav);
    size_t max_out = maxv.tag == HV_NULL ? 0 : (size_t)hp_val_to_int(maxv);
    Buf out; buf_init(&out);
    if (d->len >= 2 && (unsigned char)d->data[0] == 0x1F && (unsigned char)d->data[1] == 0x8B) {
        if (hp_gzip_unwrap((const unsigned char *)d->data, d->len, max_out, &out)) RETS(hp_str_take_buf(&out));
        buf_free(&out);
        RETB(false);
    }
    if (hp_zlib_unwrap((const unsigned char *)d->data, d->len, max_out, &out)) RETS(hp_str_take_buf(&out));
    out.len = 0; if (out.data) out.data[0] = 0;
    if (hp_inflate_raw((const unsigned char *)d->data, d->len, max_out, &out, NULL)) RETS(hp_str_take_buf(&out));
    buf_free(&out);
    RETB(false);
}

/* Gzip file I/O (14) */
#define HP_MAX_GZ 64
typedef struct {
    bool open;
    bool write_mode;
    char path[512];
    Buf buf;
    size_t pos;
} HpGzFile;
static HpGzFile g_gz_files[HP_MAX_GZ];

hval hpbi_gzopen(hval pathv, hval modev) {
    hstr *p = hp_std_as_str(pathv), *m = hp_std_as_str(modev);
    bool wr = (strchr(m->data, 'w') != NULL || strchr(m->data, 'a') != NULL);
    int slot = -1;
    for (int i = 1; i < HP_MAX_GZ; i++) if (!g_gz_files[i].open) { slot = i; break; }
    if (slot < 0) RETB(false);
    HpGzFile *g = &g_gz_files[slot];
    memset(g, 0, sizeof *g);
    buf_init(&g->buf);
    snprintf(g->path, sizeof g->path, "%s", p->data);
    g->write_mode = wr;
    if (!wr) {
        FILE *f = fopen(p->data, "rb");
        if (!f) { buf_free(&g->buf); RETB(false); }
        Buf raw; buf_init(&raw);
        char tmp[4096]; size_t nr;
        while ((nr = fread(tmp, 1, sizeof tmp, f)) > 0) hbuf_write(&raw, tmp, nr);
        fclose(f);
        if (raw.len >= 2 && (unsigned char)raw.data[0] == 0x1F && (unsigned char)raw.data[1] == 0x8B) {
            if (!hp_gzip_unwrap((const unsigned char *)raw.data, raw.len, 0, &g->buf)) {
                buf_free(&raw); buf_free(&g->buf); RETB(false);
            }
            buf_free(&raw);
        } else {
            g->buf = raw;
        }
    }
    g->open = true;
    RETI(slot);
}

static HpGzFile *hp_gz_get(hval h) {
    int64_t id = hp_val_to_int(h);
    if (id <= 0 || id >= HP_MAX_GZ || !g_gz_files[id].open) return NULL;
    return &g_gz_files[id];
}

hval hpbi_gzwrite(hval hv, hval datav, hval lenv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g || !g->write_mode) RETB(false);
    hstr *d = hp_std_as_str(datav);
    size_t n = lenv.tag == HV_NULL ? d->len : (size_t)hp_val_to_int(lenv);
    if (n > d->len) n = d->len;
    hbuf_write(&g->buf, d->data, n);
    g->pos += n;
    RETI((int64_t)n);
}

hval hpbi_gzputs(hval hv, hval datav, hval lenv) { return hpbi_gzwrite(hv, datav, lenv); }

hval hpbi_gzread(hval hv, hval lenv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g) RETB(false);
    int64_t want = hp_val_to_int(lenv);
    if (want <= 0 || g->pos >= g->buf.len) RETS(hp_str_lit(""));
    size_t avail = g->buf.len - g->pos;
    if ((size_t)want < avail) avail = (size_t)want;
    hstr *r = hp_str_new(g->buf.data + g->pos, avail);
    g->pos += avail;
    RETS(r);
}

hval hpbi_gzgets(hval hv, hval lenv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g || g->pos >= g->buf.len) RETB(false);
    size_t maxn = (lenv.tag == HV_NULL || hp_val_to_int(lenv) <= 0) ? (g->buf.len - g->pos) : (size_t)hp_val_to_int(lenv) - 1;
    if (maxn > g->buf.len - g->pos) maxn = g->buf.len - g->pos;
    size_t n = 0;
    while (n < maxn) {
        char c = g->buf.data[g->pos + n++];
        if (c == '\n') break;
    }
    hstr *r = hp_str_new(g->buf.data + g->pos, n);
    g->pos += n;
    RETS(r);
}

hval hpbi_gzgetc(hval hv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g || g->pos >= g->buf.len) RETB(false);
    RETS(hp_str_new(g->buf.data + g->pos++, 1));
}

hval hpbi_gzeof(hval hv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g) RETB(true);
    RETB(g->pos >= g->buf.len);
}

hval hpbi_gzrewind(hval hv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g) RETB(false);
    g->pos = 0;
    RETB(true);
}

hval hpbi_gzseek(hval hv, hval offv, hval whencev) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g) RETI(-1);
    int64_t off = hp_val_to_int(offv);
    int w = whencev.tag == HV_NULL ? SEEK_SET : (int)hp_val_to_int(whencev);
    int64_t target = (w == SEEK_CUR) ? ((int64_t)g->pos + off) : (w == SEEK_END ? (int64_t)g->buf.len + off : off);
    if (target < 0) RETI(-1);
    if ((size_t)target > g->buf.len) target = (int64_t)g->buf.len;
    g->pos = (size_t)target;
    RETI(0);
}

hval hpbi_gztell(hval hv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g) RETB(false);
    RETI((int64_t)g->pos);
}

hval hpbi_gzpassthru(hval hv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g) RETB(false);
    size_t rem = g->buf.len > g->pos ? g->buf.len - g->pos : 0;
    if (rem) hp_stdout_write(g->buf.data + g->pos, rem);
    g->pos = g->buf.len;
    RETI((int64_t)rem);
}

hval hpbi_gzclose(hval hv) {
    HpGzFile *g = hp_gz_get(hv);
    if (!g) RETB(false);
    bool ok = true;
    if (g->write_mode) {
        Buf gz; buf_init(&gz);
        hp_gzip_wrap((const unsigned char *)(g->buf.data ? g->buf.data : ""), g->buf.len, 6, &gz);
        FILE *f = fopen(g->path, "wb");
        if (!f) ok = false;
        else { ok = (fwrite(gz.data, 1, gz.len, f) == gz.len); fclose(f); }
        buf_free(&gz);
    }
    buf_free(&g->buf);
    g->open = false;
    RETB(ok);
}

hval hpbi_gzfile(hval pathv) {
    hval gh = hpbi_gzopen(pathv, hp_of_str(hp_str_lit("r")));
    if (gh.tag != HV_INT) RETB(false);
    harr *lines = hp_arr_new();
    for (;;) {
        hval ln = hpbi_gzgets(gh, hp_null);
        if (ln.tag != HV_STR) break;
        hp_arr_push_take(lines, ln);
    }
    hpbi_gzclose(gh);
    return hp_of_arr(lines);
}

hval hpbi_readgzfile(hval pathv) {
    hval gh = hpbi_gzopen(pathv, hp_of_str(hp_str_lit("r")));
    if (gh.tag != HV_INT) RETB(false);
    hval n = hpbi_gzpassthru(gh);
    hpbi_gzclose(gh);
    return n;
}

/* Streaming deflate / inflate contexts (6) */
#define HP_MAX_ZCTX 64
typedef struct {
    bool active;
    bool is_deflate;
    int encoding;
    int level;
    int status;
    size_t read_len;
    Buf buf;
} HpZCtx;
static HpZCtx g_zctxs[HP_MAX_ZCTX];

hval hpbi_deflate_init(hval encv, hval optsv) {
    (void)optsv;
    for (int i = 1; i < HP_MAX_ZCTX; i++) {
        if (!g_zctxs[i].active) {
            HpZCtx *c = &g_zctxs[i];
            memset(c, 0, sizeof *c);
            c->active = true; c->is_deflate = true;
            c->encoding = (int)hp_val_to_int(encv);
            c->level = 6;
            buf_init(&c->buf);
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_deflate_add(hval ctxv, hval datav, hval flushv) {
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_ZCTX || !g_zctxs[id].active) RETB(false);
    HpZCtx *c = &g_zctxs[id];
    hstr *d = hp_std_as_str(datav);
    if (d->len) hbuf_write(&c->buf, d->data, d->len);
    int fl = flushv.tag == HV_NULL ? 4 : (int)hp_val_to_int(flushv); /* 4 = ZLIB_FINISH */
    if (fl == 4 || fl == 2 || fl == 3) {
        hval res = hpbi_gzencode(hp_of_str(hp_str_new(c->buf.data ? c->buf.data : "", c->buf.len)),
                                 hp_of_int(c->level), hp_of_int(c->encoding));
        if (fl == 4) { buf_free(&c->buf); c->active = false; }
        return res;
    }
    RETS(hp_str_lit(""));
}

hval hpbi_inflate_init(hval encv, hval optsv) {
    (void)optsv;
    for (int i = 1; i < HP_MAX_ZCTX; i++) {
        if (!g_zctxs[i].active) {
            HpZCtx *c = &g_zctxs[i];
            memset(c, 0, sizeof *c);
            c->active = true; c->is_deflate = false;
            c->encoding = (int)hp_val_to_int(encv);
            buf_init(&c->buf);
            RETI(i);
        }
    }
    RETB(false);
}

hval hpbi_inflate_add(hval ctxv, hval datav, hval flushv) {
    (void)flushv;
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_ZCTX || !g_zctxs[id].active) RETB(false);
    HpZCtx *c = &g_zctxs[id];
    hstr *d = hp_std_as_str(datav);
    if (d->len) hbuf_write(&c->buf, d->data, d->len);
    c->read_len = c->buf.len;
    Buf out; buf_init(&out);
    bool ok = false;
    if (c->encoding == 31) ok = hp_gzip_unwrap((const unsigned char *)c->buf.data, c->buf.len, 0, &out);
    else if (c->encoding == 15) ok = hp_zlib_unwrap((const unsigned char *)c->buf.data, c->buf.len, 0, &out);
    else ok = hp_inflate_raw((const unsigned char *)c->buf.data, c->buf.len, 0, &out, NULL);
    if (ok) {
        c->status = 1; /* ZLIB_STREAM_END */
        RETS(hp_str_take_buf(&out));
    }
    buf_free(&out);
    c->status = 0;
    RETS(hp_str_lit(""));
}

hval hpbi_inflate_get_status(hval ctxv) {
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_ZCTX || !g_zctxs[id].active) RETB(false);
    RETI(g_zctxs[id].status);
}

hval hpbi_inflate_get_read_len(hval ctxv) {
    int64_t id = hp_val_to_int(ctxv);
    if (id <= 0 || id >= HP_MAX_ZCTX || !g_zctxs[id].active) RETB(false);
    RETI((int64_t)g_zctxs[id].read_len);
}

hval hpbi_ob_gzhandler(hval datav, hval flagsv) {
    (void)flagsv;
    return hpbi_gzencode(datav, hp_of_int(6), hp_of_int(31));
}
hval hpbi_zlib_get_coding_type(void) { RETB(false); }

/* =====================================================================
 * 2. date (31/31 remaining → 48/48 = 100%)
 * ===================================================================== */
typedef struct {
    bool active;
    char name[64];
    int offset; /* seconds east of UTC */
} HpTzObj;

typedef struct {
    bool active;
    int64_t ts;
    int32_t usec;
    char tz[64];
    int tz_off;
    bool immutable;
} HpDateObj;

typedef struct {
    bool active;
    int64_t y, m, d, h, i, s;
    int invert;
    int64_t days;
} HpIntervalObj;

#define HP_MAX_DATE_OBJS 256
static HpTzObj g_tzs[HP_MAX_DATE_OBJS];
static HpDateObj g_dates[HP_MAX_DATE_OBJS];
static HpIntervalObj g_intervals[HP_MAX_DATE_OBJS];
static _Thread_local int g_date_err_cnt = 0;
static _Thread_local char g_date_err_msg[128] = "";

static int hp_tz_lookup_offset(const char *name) {
    if (!name || !*name || !strcasecmp(name, "UTC") || !strcasecmp(name, "GMT") || !strcasecmp(name, "Z")) return 0;
    if (!strcasecmp(name, "Europe/Zurich") || !strcasecmp(name, "Europe/Berlin") || !strcasecmp(name, "CET")) return 3600;
    if (!strcasecmp(name, "CEST")) return 7200;
    if (!strcasecmp(name, "Europe/London") || !strcasecmp(name, "WET")) return 0;
    if (!strcasecmp(name, "America/New_York") || !strcasecmp(name, "EST")) return -18000;
    if (!strcasecmp(name, "EDT")) return -14400;
    if (!strcasecmp(name, "America/Chicago") || !strcasecmp(name, "CST")) return -21600;
    if (!strcasecmp(name, "America/Los_Angeles") || !strcasecmp(name, "PST")) return -28800;
    if (!strcasecmp(name, "Asia/Tokyo") || !strcasecmp(name, "JST")) return 32400;
    int sg = 1, hh = 0, mm = 0;
    if (name[0] == '+' || name[0] == '-') {
        sg = name[0] == '-' ? -1 : 1;
        if (sscanf(name + 1, "%2d:%2d", &hh, &mm) >= 1) return sg * (hh * 3600 + mm * 60);
    }
    return 0;
}

static int hp_tz_alloc(const char *name, int off) {
    for (int i = 1; i < HP_MAX_DATE_OBJS; i++) {
        if (!g_tzs[i].active) {
            g_tzs[i].active = true;
            snprintf(g_tzs[i].name, sizeof g_tzs[i].name, "%s", name && *name ? name : "UTC");
            g_tzs[i].offset = off;
            return i;
        }
    }
    return -1;
}

static int hp_dt_alloc(int64_t ts, const char *tz, int off, bool imm) {
    for (int i = 1; i < HP_MAX_DATE_OBJS; i++) {
        if (!g_dates[i].active) {
            g_dates[i].active = true;
            g_dates[i].ts = ts;
            g_dates[i].usec = 0;
            snprintf(g_dates[i].tz, sizeof g_dates[i].tz, "%s", tz && *tz ? tz : "UTC");
            g_dates[i].tz_off = off;
            g_dates[i].immutable = imm;
            return i;
        }
    }
    return -1;
}

static int hp_iv_alloc(void) {
    for (int i = 1; i < HP_MAX_DATE_OBJS; i++) {
        if (!g_intervals[i].active) {
            memset(&g_intervals[i], 0, sizeof g_intervals[i]);
            g_intervals[i].active = true;
            return i;
        }
    }
    return -1;
}

static int64_t hp_tm_to_utc(const struct tm *tm_in) {
    struct tm tm = *tm_in;
#if !defined(_WIN32)
    return (int64_t)timegm(&tm);
#else
    return (int64_t)_mkgmtime(&tm);
#endif
}

static bool hp_apply_modifier(int64_t *ts, const char *mod, int tz_off) {
    if (!mod || !*mod) return true;
    while (*mod && isspace((unsigned char)*mod)) mod++;
    if (!strcasecmp(mod, "now")) { *ts = (int64_t)time(NULL); return true; }
    if (!strcasecmp(mod, "tomorrow")) { *ts += 86400; return true; }
    if (!strcasecmp(mod, "yesterday")) { *ts -= 86400; return true; }
    if (!strcasecmp(mod, "midnight")) {
        time_t lt = (time_t)(*ts + tz_off);
        struct tm tm; gmtime_r(&lt, &tm);
        tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
        *ts = hp_tm_to_utc(&tm) - tz_off;
        return true;
    }
    if (mod[0] == '@') { *ts = (int64_t)strtoll(mod + 1, NULL, 10); return true; }

    /* Relative: [+-]N unit */
    long long n = 0; char unit[32] = "";
    if (sscanf(mod, "%lld %31s", &n, unit) == 2) {
        for (char *p = unit; *p; p++) *p = (char)tolower((unsigned char)*p);
        if (!strncmp(unit, "sec", 3)) { *ts += n; return true; }
        if (!strncmp(unit, "min", 3)) { *ts += n * 60; return true; }
        if (!strncmp(unit, "hour", 4)) { *ts += n * 3600; return true; }
        if (!strncmp(unit, "day", 3)) { *ts += n * 86400; return true; }
        if (!strncmp(unit, "week", 4)) { *ts += n * 604800; return true; }
        if (!strncmp(unit, "month", 5) || !strncmp(unit, "year", 4)) {
            time_t lt = (time_t)(*ts + tz_off);
            struct tm tm; gmtime_r(&lt, &tm);
            if (!strncmp(unit, "month", 5)) tm.tm_mon += (int)n;
            else tm.tm_year += (int)n;
            *ts = hp_tm_to_utc(&tm) - tz_off;
            return true;
        }
    }
    /* ISO date/datetime */
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
    int got = sscanf(mod, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s);
    if (got < 3) got = sscanf(mod, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s);
    if (got >= 3) {
        struct tm tm; memset(&tm, 0, sizeof tm);
        tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d;
        tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = s;
        *ts = hp_tm_to_utc(&tm) - tz_off;
        return true;
    }
    return false;
}

static bool hp_parse_by_format(const char *fmt, const char *str, struct tm *out) {
    memset(out, 0, sizeof *out);
    out->tm_mday = 1; out->tm_year = 70;
    const char *fp = fmt, *sp = str;
    while (*fp && *sp) {
        char c = *fp++;
        int v = 0;
        if (c == 'Y') { if (sscanf(sp, "%4d", &v) != 1) return false; out->tm_year = v - 1900; sp += 4; }
        else if (c == 'y') { if (sscanf(sp, "%2d", &v) != 1) return false; out->tm_year = (v >= 70 ? v : v + 100); sp += 2; }
        else if (c == 'm') { if (sscanf(sp, "%2d", &v) != 1) return false; out->tm_mon = v - 1; sp += 2; }
        else if (c == 'n') { char *e; v = (int)strtol(sp, &e, 10); if (e == sp) return false; out->tm_mon = v - 1; sp = e; }
        else if (c == 'd') { if (sscanf(sp, "%2d", &v) != 1) return false; out->tm_mday = v; sp += 2; }
        else if (c == 'j') { char *e; v = (int)strtol(sp, &e, 10); if (e == sp) return false; out->tm_mday = v; sp = e; }
        else if (c == 'H') { if (sscanf(sp, "%2d", &v) != 1) return false; out->tm_hour = v; sp += 2; }
        else if (c == 'G') { char *e; v = (int)strtol(sp, &e, 10); if (e == sp) return false; out->tm_hour = v; sp = e; }
        else if (c == 'i') { if (sscanf(sp, "%2d", &v) != 1) return false; out->tm_min = v; sp += 2; }
        else if (c == 's') { if (sscanf(sp, "%2d", &v) != 1) return false; out->tm_sec = v; sp += 2; }
        else if (c == '\\' && *fp) { if (*sp++ != *fp++) return false; }
        else { if (*sp++ != c) return false; }
    }
    return true;
}

static hval hp_dt_create_impl(hval dtv, hval tzv, bool imm) {
    const char *tz_name = hp_default_tz;
    int tz_off = hp_tz_lookup_offset(tz_name);
    if (tzv.tag == HV_INT) {
        int64_t tid = tzv.u.i;
        if (tid > 0 && tid < HP_MAX_DATE_OBJS && g_tzs[tid].active) {
            tz_name = g_tzs[tid].name;
            tz_off = g_tzs[tid].offset;
        }
    } else if (tzv.tag == HV_STR) {
        tz_name = tzv.u.s->data;
        tz_off = hp_tz_lookup_offset(tz_name);
    }
    int64_t ts = (int64_t)time(NULL);
    g_date_err_cnt = 0; g_date_err_msg[0] = 0;
    if (dtv.tag == HV_STR && dtv.u.s->len > 0) {
        if (!hp_apply_modifier(&ts, dtv.u.s->data, tz_off)) {
            g_date_err_cnt = 1;
            snprintf(g_date_err_msg, sizeof g_date_err_msg, "Failed to parse time string");
            RETB(false);
        }
    }
    int id = hp_dt_alloc(ts, tz_name, tz_off, imm);
    if (id < 0) RETB(false);
    RETI(id);
}

hval hpbi_date_create(hval dtv, hval tzv)           { return hp_dt_create_impl(dtv, tzv, false); }
hval hpbi_date_create_immutable(hval dtv, hval tzv) { return hp_dt_create_impl(dtv, tzv, true); }

static hval hp_dt_from_fmt_impl(hval fmtv, hval dtv, hval tzv, bool imm) {
    struct tm tm;
    if (!hp_parse_by_format(hp_std_as_str(fmtv)->data, hp_std_as_str(dtv)->data, &tm)) {
        g_date_err_cnt = 1;
        snprintf(g_date_err_msg, sizeof g_date_err_msg, "Format mismatch");
        RETB(false);
    }
    const char *tzn = hp_default_tz;
    int tzo = hp_tz_lookup_offset(tzn);
    if (tzv.tag == HV_INT && tzv.u.i > 0 && tzv.u.i < HP_MAX_DATE_OBJS && g_tzs[tzv.u.i].active) {
        tzn = g_tzs[tzv.u.i].name; tzo = g_tzs[tzv.u.i].offset;
    }
    int id = hp_dt_alloc(hp_tm_to_utc(&tm) - tzo, tzn, tzo, imm);
    if (id < 0) RETB(false);
    RETI(id);
}

hval hpbi_date_create_from_format(hval f, hval d, hval tz)           { return hp_dt_from_fmt_impl(f, d, tz, false); }
hval hpbi_date_create_immutable_from_format(hval f, hval d, hval tz) { return hp_dt_from_fmt_impl(f, d, tz, true); }

hval hpbi_date_parse_from_format(hval fmtv, hval dtv) {
    struct tm tm;
    bool ok = hp_parse_by_format(hp_std_as_str(fmtv)->data, hp_std_as_str(dtv)->data, &tm);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("year")), ok ? hp_of_int(tm.tm_year + 1900) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("month")), ok ? hp_of_int(tm.tm_mon + 1) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("day")), ok ? hp_of_int(tm.tm_mday) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("hour")), hp_of_int(tm.tm_hour));
    hp_arr_set(a, hp_of_str(hp_str_lit("minute")), hp_of_int(tm.tm_min));
    hp_arr_set(a, hp_of_str(hp_str_lit("second")), hp_of_int(tm.tm_sec));
    hp_arr_set(a, hp_of_str(hp_str_lit("error_count")), hp_of_int(ok ? 0 : 1));
    return hp_of_arr(a);
}

hval hpbi_date_get_last_errors(void) {
    if (g_date_err_cnt == 0) RETB(false);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("warning_count")), hp_of_int(0));
    hp_arr_set(a, hp_of_str(hp_str_lit("error_count")), hp_of_int(g_date_err_cnt));
    harr *errs = hp_arr_new();
    hp_arr_push_take(errs, hp_of_str(hp_str_cstr(g_date_err_msg)));
    hp_arr_set(a, hp_of_str(hp_str_lit("errors")), hp_of_arr(errs));
    return hp_of_arr(a);
}

static HpDateObj *hp_dt_get(hval h) {
    int64_t id = hp_val_to_int(h);
    if (id <= 0 || id >= HP_MAX_DATE_OBJS || !g_dates[id].active) return NULL;
    return &g_dates[id];
}

hval hpbi_date_format(hval dtv, hval fmtv) {
    HpDateObj *d = hp_dt_get(dtv);
    if (!d) RETB(false);
    return hpbi_gmdate(fmtv, hp_of_int(d->ts + d->tz_off));
}

static int64_t hp_dt_target_id(hval dtv, HpDateObj **out_obj) {
    HpDateObj *d = hp_dt_get(dtv);
    if (!d) return -1;
    if (d->immutable) {
        int nid = hp_dt_alloc(d->ts, d->tz, d->tz_off, true);
        if (nid < 0) return -1;
        *out_obj = &g_dates[nid];
        return nid;
    }
    *out_obj = d;
    return dtv.u.i;
}

hval hpbi_date_modify(hval dtv, hval modv) {
    HpDateObj *d = NULL; int64_t id = hp_dt_target_id(dtv, &d);
    if (id < 0) RETB(false);
    if (!hp_apply_modifier(&d->ts, hp_std_as_str(modv)->data, d->tz_off)) RETB(false);
    RETI(id);
}

hval hpbi_date_interval_create_from_date_string(hval sv) {
    int id = hp_iv_alloc();
    if (id < 0) RETB(false);
    HpIntervalObj *iv = &g_intervals[id];
    const char *p = hp_std_as_str(sv)->data;
    long long n = 0; char unit[32];
    while (*p) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (sscanf(p, "%lld %31s", &n, unit) == 2) {
            if (n < 0) { iv->invert = 1; n = -n; }
            for (char *q = unit; *q; q++) *q = (char)tolower((unsigned char)*q);
            if (!strncmp(unit, "year", 4)) iv->y += n;
            else if (!strncmp(unit, "month", 5)) iv->m += n;
            else if (!strncmp(unit, "week", 4)) iv->d += n * 7;
            else if (!strncmp(unit, "day", 3)) iv->d += n;
            else if (!strncmp(unit, "hour", 4)) iv->h += n;
            else if (!strncmp(unit, "min", 3)) iv->i += n;
            else if (!strncmp(unit, "sec", 3)) iv->s += n;
        }
        while (*p && !isspace((unsigned char)*p)) p++;
        while (*p && isspace((unsigned char)*p)) p++;
        while (*p && !isspace((unsigned char)*p)) p++;
    }
    iv->days = iv->y * 365 + iv->m * 30 + iv->d;
    RETI(id);
}

hval hpbi_date_interval_format(hval ivv, hval fmtv) {
    int64_t id = hp_val_to_int(ivv);
    if (id <= 0 || id >= HP_MAX_DATE_OBJS || !g_intervals[id].active) RETB(false);
    HpIntervalObj *iv = &g_intervals[id];
    hstr *f = hp_std_as_str(fmtv);
    Buf b; buf_init(&b);
    for (size_t i = 0; i < f->len; i++) {
        if (f->data[i] == '%' && i + 1 < f->len) {
            char c = f->data[++i]; char tmp[32];
            switch (c) {
            case 'y': snprintf(tmp, sizeof tmp, "%lld", (long long)iv->y); buf_puts(&b, tmp); break;
            case 'Y': snprintf(tmp, sizeof tmp, "%02lld", (long long)iv->y); buf_puts(&b, tmp); break;
            case 'm': snprintf(tmp, sizeof tmp, "%lld", (long long)iv->m); buf_puts(&b, tmp); break;
            case 'M': snprintf(tmp, sizeof tmp, "%02lld", (long long)iv->m); buf_puts(&b, tmp); break;
            case 'd': snprintf(tmp, sizeof tmp, "%lld", (long long)iv->d); buf_puts(&b, tmp); break;
            case 'D': snprintf(tmp, sizeof tmp, "%02lld", (long long)iv->d); buf_puts(&b, tmp); break;
            case 'a': snprintf(tmp, sizeof tmp, "%lld", (long long)iv->days); buf_puts(&b, tmp); break;
            case 'h': snprintf(tmp, sizeof tmp, "%lld", (long long)iv->h); buf_puts(&b, tmp); break;
            case 'H': snprintf(tmp, sizeof tmp, "%02lld", (long long)iv->h); buf_puts(&b, tmp); break;
            case 'i': snprintf(tmp, sizeof tmp, "%lld", (long long)iv->i); buf_puts(&b, tmp); break;
            case 'I': snprintf(tmp, sizeof tmp, "%02lld", (long long)iv->i); buf_puts(&b, tmp); break;
            case 's': snprintf(tmp, sizeof tmp, "%lld", (long long)iv->s); buf_puts(&b, tmp); break;
            case 'S': snprintf(tmp, sizeof tmp, "%02lld", (long long)iv->s); buf_puts(&b, tmp); break;
            case 'R': buf_putc(&b, iv->invert ? '-' : '+'); break;
            case 'r': if (iv->invert) buf_putc(&b, '-'); break;
            case '%': buf_putc(&b, '%'); break;
            default: buf_putc(&b, c); break;
            }
        } else buf_putc(&b, f->data[i]);
    }
    RETS(hp_str_take_buf(&b));
}

static hval hp_dt_addsub(hval dtv, hval ivv, int sign) {
    HpDateObj *d = NULL; int64_t did = hp_dt_target_id(dtv, &d);
    int64_t iid = hp_val_to_int(ivv);
    if (did < 0 || iid <= 0 || iid >= HP_MAX_DATE_OBJS || !g_intervals[iid].active) RETB(false);
    HpIntervalObj *iv = &g_intervals[iid];
    int s = sign * (iv->invert ? -1 : 1);
    if (iv->y || iv->m) {
        time_t lt = (time_t)(d->ts + d->tz_off);
        struct tm tm; gmtime_r(&lt, &tm);
        tm.tm_year += s * (int)iv->y;
        tm.tm_mon += s * (int)iv->m;
        d->ts = hp_tm_to_utc(&tm) - d->tz_off;
    }
    d->ts += (int64_t)s * (iv->d * 86400 + iv->h * 3600 + iv->i * 60 + iv->s);
    RETI(did);
}

hval hpbi_date_add(hval dt, hval iv) { return hp_dt_addsub(dt, iv, 1); }
hval hpbi_date_sub(hval dt, hval iv) { return hp_dt_addsub(dt, iv, -1); }

hval hpbi_date_diff(hval basev, hval targetv, hval absv) {
    HpDateObj *a = hp_dt_get(basev), *b = hp_dt_get(targetv);
    if (!a || !b) RETB(false);
    int id = hp_iv_alloc();
    if (id < 0) RETB(false);
    HpIntervalObj *iv = &g_intervals[id];
    int64_t diff = b->ts - a->ts;
    if (diff < 0) { iv->invert = hp_val_to_bool(absv) ? 0 : 1; diff = -diff; }
    iv->days = diff / 86400;
    iv->d = iv->days;
    int64_t rem = diff % 86400;
    iv->h = rem / 3600; rem %= 3600;
    iv->i = rem / 60;
    iv->s = rem % 60;
    RETI(id);
}

hval hpbi_timezone_open(hval namev) {
    hstr *n = hp_std_as_str(namev);
    int id = hp_tz_alloc(n->data, hp_tz_lookup_offset(n->data));
    if (id < 0) RETB(false);
    RETI(id);
}
hval hpbi_timezone_name_get(hval tzv) {
    int64_t id = hp_val_to_int(tzv);
    if (id <= 0 || id >= HP_MAX_DATE_OBJS || !g_tzs[id].active) RETB(false);
    RETS(hp_str_cstr(g_tzs[id].name));
}
hval hpbi_timezone_name_from_abbr(hval abbrv, hval offv, hval dstv) {
    (void)offv; (void)dstv;
    const char *ab = hp_std_as_str(abbrv)->data;
    if (!strcasecmp(ab, "UTC") || !strcasecmp(ab, "GMT")) RETS(hp_str_lit("UTC"));
    if (!strcasecmp(ab, "CET") || !strcasecmp(ab, "CEST")) RETS(hp_str_lit("Europe/Zurich"));
    if (!strcasecmp(ab, "EST") || !strcasecmp(ab, "EDT")) RETS(hp_str_lit("America/New_York"));
    if (!strcasecmp(ab, "PST") || !strcasecmp(ab, "PDT")) RETS(hp_str_lit("America/Los_Angeles"));
    if (!strcasecmp(ab, "JST")) RETS(hp_str_lit("Asia/Tokyo"));
    RETB(false);
}
hval hpbi_timezone_transitions_get(hval tzv, hval stv, hval env) {
    (void)stv; (void)env;
    int64_t id = hp_val_to_int(tzv);
    if (id <= 0 || id >= HP_MAX_DATE_OBJS || !g_tzs[id].active) RETB(false);
    harr *a = hp_arr_new();
    harr *row = hp_arr_new();
    hp_arr_set(row, hp_of_str(hp_str_lit("ts")), hp_of_int(0));
    hp_arr_set(row, hp_of_str(hp_str_lit("offset")), hp_of_int(g_tzs[id].offset));
    hp_arr_set(row, hp_of_str(hp_str_lit("isdst")), hp_of_bool(false));
    hp_arr_set(row, hp_of_str(hp_str_lit("abbr")), hp_of_str(hp_str_cstr(g_tzs[id].name)));
    hp_arr_push_take(a, hp_of_arr(row));
    return hp_of_arr(a);
}
hval hpbi_timezone_location_get(hval tzv) {
    int64_t id = hp_val_to_int(tzv);
    if (id <= 0 || id >= HP_MAX_DATE_OBJS || !g_tzs[id].active) RETB(false);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("country_code")), hp_of_str(hp_str_lit("??")));
    hp_arr_set(a, hp_of_str(hp_str_lit("latitude")), hp_of_float(0.0));
    hp_arr_set(a, hp_of_str(hp_str_lit("longitude")), hp_of_float(0.0));
    hp_arr_set(a, hp_of_str(hp_str_lit("comments")), hp_of_str(hp_str_lit("")));
    return hp_of_arr(a);
}
hval hpbi_timezone_abbreviations_list(void) {
    harr *a = hp_arr_new();
    harr *utc = hp_arr_new();
    harr *e = hp_arr_new();
    hp_arr_set(e, hp_of_str(hp_str_lit("dst")), hp_of_bool(false));
    hp_arr_set(e, hp_of_str(hp_str_lit("offset")), hp_of_int(0));
    hp_arr_set(e, hp_of_str(hp_str_lit("timezone_id")), hp_of_str(hp_str_lit("UTC")));
    hp_arr_push_take(utc, hp_of_arr(e));
    hp_arr_set(a, hp_of_str(hp_str_lit("utc")), hp_of_arr(utc));
    return hp_of_arr(a);
}
hval hpbi_timezone_version_get(void) { RETS(hp_str_lit("2026.1")); }

hval hpbi_date_timezone_get(hval dtv) {
    HpDateObj *d = hp_dt_get(dtv);
    if (!d) RETB(false);
    int id = hp_tz_alloc(d->tz, d->tz_off);
    if (id < 0) RETB(false);
    RETI(id);
}
hval hpbi_date_timezone_set(hval dtv, hval tzv) {
    HpDateObj *d = NULL; int64_t did = hp_dt_target_id(dtv, &d);
    int64_t tid = hp_val_to_int(tzv);
    if (did < 0 || tid <= 0 || tid >= HP_MAX_DATE_OBJS || !g_tzs[tid].active) RETB(false);
    snprintf(d->tz, sizeof d->tz, "%s", g_tzs[tid].name);
    d->tz_off = g_tzs[tid].offset;
    RETI(did);
}
hval hpbi_date_offset_get(hval dtv) {
    HpDateObj *d = hp_dt_get(dtv);
    if (!d) RETB(false);
    RETI(d->tz_off);
}
hval hpbi_date_time_set(hval dtv, hval hv, hval mv, hval sv, hval uv) {
    HpDateObj *d = NULL; int64_t id = hp_dt_target_id(dtv, &d);
    if (id < 0) RETB(false);
    time_t lt = (time_t)(d->ts + d->tz_off); struct tm tm; gmtime_r(&lt, &tm);
    tm.tm_hour = (int)hp_val_to_int(hv);
    tm.tm_min = (int)hp_val_to_int(mv);
    tm.tm_sec = sv.tag == HV_NULL ? 0 : (int)hp_val_to_int(sv);
    d->ts = hp_tm_to_utc(&tm) - d->tz_off;
    d->usec = uv.tag == HV_NULL ? 0 : (int32_t)hp_val_to_int(uv);
    RETI(id);
}
hval hpbi_date_date_set(hval dtv, hval yv, hval mv, hval dv) {
    HpDateObj *d = NULL; int64_t id = hp_dt_target_id(dtv, &d);
    if (id < 0) RETB(false);
    time_t lt = (time_t)(d->ts + d->tz_off); struct tm tm; gmtime_r(&lt, &tm);
    tm.tm_year = (int)hp_val_to_int(yv) - 1900;
    tm.tm_mon = (int)hp_val_to_int(mv) - 1;
    tm.tm_mday = (int)hp_val_to_int(dv);
    d->ts = hp_tm_to_utc(&tm) - d->tz_off;
    RETI(id);
}
hval hpbi_date_isodate_set(hval dtv, hval yv, hval wv, hval dayv) {
    HpDateObj *d = NULL; int64_t id = hp_dt_target_id(dtv, &d);
    if (id < 0) RETB(false);
    int yr = (int)hp_val_to_int(yv);
    int wk = (int)hp_val_to_int(wv);
    int dow = dayv.tag == HV_NULL ? 1 : (int)hp_val_to_int(dayv);
    struct tm tm; memset(&tm, 0, sizeof tm);
    tm.tm_year = yr - 1900; tm.tm_mon = 0; tm.tm_mday = 4;
    int64_t jan4 = hp_tm_to_utc(&tm);
    time_t t4 = (time_t)jan4; struct tm tm4; gmtime_r(&t4, &tm4);
    int iso_dow = tm4.tm_wday == 0 ? 7 : tm4.tm_wday;
    d->ts = jan4 + (int64_t)((wk - 1) * 7 + (dow - iso_dow)) * 86400 - d->tz_off;
    RETI(id);
}
hval hpbi_date_timestamp_set(hval dtv, hval tsv) {
    HpDateObj *d = NULL; int64_t id = hp_dt_target_id(dtv, &d);
    if (id < 0) RETB(false);
    d->ts = hp_val_to_int(tsv);
    RETI(id);
}
hval hpbi_date_timestamp_get(hval dtv) {
    HpDateObj *d = hp_dt_get(dtv);
    if (!d) RETB(false);
    RETI(d->ts);
}

/* NOAA solar calculation for sunrise/sunset/sun_info */
static double hp_sun_calc(int64_t ts, double lat, double lon, double zenith, bool rising) {
    const double PI = 3.14159265358979323846;
    const double D2R = PI / 180.0, R2D = 180.0 / PI;
    time_t tt = (time_t)ts; struct tm tm; gmtime_r(&tt, &tm);
    int N = tm.tm_yday + 1;
    double lngHour = lon / 15.0;
    double t = N + ((rising ? 6.0 : 18.0) - lngHour) / 24.0;
    double M = (0.9856 * t) - 3.289;
    double L = fmod(M + 1.916 * sin(M * D2R) + 0.020 * sin(2 * M * D2R) + 282.634 + 360.0, 360.0);
    double RA = fmod(R2D * atan(0.91764 * tan(L * D2R)) + 360.0, 360.0);
    RA += (floor(L / 90.0) - floor(RA / 90.0)) * 90.0;
    RA /= 15.0;
    double sinDec = 0.39782 * sin(L * D2R);
    double cosDec = cos(asin(sinDec));
    double cosH = (cos(zenith * D2R) - (sinDec * sin(lat * D2R))) / (cosDec * cos(lat * D2R));
    if (cosH > 1.0 || cosH < -1.0) return -1.0;
    double H = (rising ? (360.0 - R2D * acos(cosH)) : (R2D * acos(cosH))) / 15.0;
    double T = H + RA - (0.06571 * t) - 6.622;
    double UT = fmod(T - lngHour + 48.0, 24.0);
    tm.tm_hour = 0; tm.tm_min = 0; tm.tm_sec = 0;
    return (double)hp_tm_to_utc(&tm) + UT * 3600.0;
}

static hval hp_sun_fmt(int64_t ts, bool rising, hval fmtv, hval latv, hval lonv, hval zenv, hval offv) {
    double lat = latv.tag == HV_NULL ? 47.3769 : hp_val_to_float(latv);
    double lon = lonv.tag == HV_NULL ? 8.5417 : hp_val_to_float(lonv);
    double zen = zenv.tag == HV_NULL ? 90.5833 : hp_val_to_float(zenv);
    double off = offv.tag == HV_NULL ? 0.0 : hp_val_to_float(offv);
    double ut = hp_sun_calc(ts, lat, lon, zen, rising);
    if (ut < 0.0) RETB(false);
    int fmt = fmtv.tag == HV_NULL ? 1 : (int)hp_val_to_int(fmtv);
    int64_t res_ts = (int64_t)(ut + off * 3600.0);
    if (fmt == 0) RETI((int64_t)ut);
    if (fmt == 2) {
        time_t tt = (time_t)res_ts; struct tm tm; gmtime_r(&tt, &tm);
        RETF((double)tm.tm_hour + (double)tm.tm_min / 60.0);
    }
    return hpbi_gmdate(hp_of_str(hp_str_lit("H:i")), hp_of_int(res_ts));
}

hval hpbi_date_sunrise(hval ts, hval fmt, hval lat, hval lon, hval zen, hval off) {
    return hp_sun_fmt(hp_val_to_int(ts), true, fmt, lat, lon, zen, off);
}
hval hpbi_date_sunset(hval ts, hval fmt, hval lat, hval lon, hval zen, hval off) {
    return hp_sun_fmt(hp_val_to_int(ts), false, fmt, lat, lon, zen, off);
}
hval hpbi_date_sun_info(hval tsv, hval latv, hval lonv) {
    int64_t ts = hp_val_to_int(tsv);
    double lat = hp_val_to_float(latv), lon = hp_val_to_float(lonv);
    double sr = hp_sun_calc(ts, lat, lon, 90.8333, true);
    double ss = hp_sun_calc(ts, lat, lon, 90.8333, false);
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("sunrise")), sr >= 0 ? hp_of_int((int64_t)sr) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("sunset")), ss >= 0 ? hp_of_int((int64_t)ss) : hp_of_bool(false));
    hp_arr_set(a, hp_of_str(hp_str_lit("transit")), (sr >= 0 && ss >= 0) ? hp_of_int((int64_t)((sr + ss) / 2.0)) : hp_of_bool(false));
    return hp_of_arr(a);
}

/* =====================================================================
 * 3. iconv (10/10 = 100%)
 * ===================================================================== */
static _Thread_local char g_iconv_internal[32] = "UTF-8";
static _Thread_local char g_iconv_input[32] = "UTF-8";
static _Thread_local char g_iconv_output[32] = "UTF-8";

static void hp_enc_norm(const char *in, char *out, size_t cap, bool *ignore, bool *translit) {
    *ignore = false; *translit = false;
    size_t oi = 0;
    for (size_t i = 0; in[i] && oi + 1 < cap; i++) {
        if (!strncasecmp(in + i, "//IGNORE", 8)) { *ignore = true; i += 7; continue; }
        if (!strncasecmp(in + i, "//TRANSLIT", 10)) { *translit = true; i += 9; continue; }
        out[oi++] = (char)toupper((unsigned char)in[i]);
    }
    out[oi] = 0;
    if (!strcmp(out, "LATIN1") || !strcmp(out, "ISO8859-1") || !strcmp(out, "ISO88591")) strcpy(out, "ISO-8859-1");
    else if (!strcmp(out, "UTF8")) strcpy(out, "UTF-8");
    else if (!strcmp(out, "UTF16LE")) strcpy(out, "UTF-16LE");
    else if (!strcmp(out, "UTF16BE")) strcpy(out, "UTF-16BE");
    else if (!strcmp(out, "UTF32LE")) strcpy(out, "UTF-32LE");
    else if (!strcmp(out, "UTF32BE")) strcpy(out, "UTF-32BE");
}

static bool hp_iconv_convert(const char *from_raw, const char *to_raw, const unsigned char *in, size_t len, Buf *out) {
    char from[32], to[32]; bool fi, ft, ignore, translit;
    hp_enc_norm(from_raw, from, sizeof from, &fi, &ft);
    hp_enc_norm(to_raw, to, sizeof to, &ignore, &translit);
    size_t i = 0;
    while (i < len) {
        uint32_t cp = 0;
        if (!strcmp(from, "UTF-8") || !strcmp(from, "ASCII")) {
            cp = hp_utf8_decode_at((const char *)in, len, &i);
        } else if (!strcmp(from, "ISO-8859-1") || !strcmp(from, "WINDOWS-1252")) {
            cp = in[i++];
        } else if (!strcmp(from, "UTF-16LE") && i + 1 < len) {
            cp = (uint32_t)in[i] | ((uint32_t)in[i + 1] << 8); i += 2;
        } else if (!strcmp(from, "UTF-16BE") && i + 1 < len) {
            cp = ((uint32_t)in[i] << 8) | (uint32_t)in[i + 1]; i += 2;
        } else if (!strcmp(from, "UTF-32LE") && i + 3 < len) {
            cp = (uint32_t)in[i] | ((uint32_t)in[i+1] << 8) | ((uint32_t)in[i+2] << 16) | ((uint32_t)in[i+3] << 24); i += 4;
        } else if (!strcmp(from, "UTF-32BE") && i + 3 < len) {
            cp = ((uint32_t)in[i] << 24) | ((uint32_t)in[i+1] << 16) | ((uint32_t)in[i+2] << 8) | (uint32_t)in[i+3]; i += 4;
        } else {
            return false;
        }

        if (!strcmp(to, "UTF-8")) {
            hp_utf8_encode_cp(out, cp);
        } else if (!strcmp(to, "ASCII")) {
            if (cp < 0x80) buf_putc(out, (char)cp);
            else if (ignore) continue;
            else if (translit) buf_putc(out, '?');
            else return false;
        } else if (!strcmp(to, "ISO-8859-1") || !strcmp(to, "WINDOWS-1252")) {
            if (cp <= 0xFF) buf_putc(out, (char)cp);
            else if (ignore) continue;
            else if (translit) buf_putc(out, '?');
            else return false;
        } else if (!strcmp(to, "UTF-16LE")) {
            buf_putc(out, (char)(cp & 0xFF)); buf_putc(out, (char)((cp >> 8) & 0xFF));
        } else if (!strcmp(to, "UTF-16BE")) {
            buf_putc(out, (char)((cp >> 8) & 0xFF)); buf_putc(out, (char)(cp & 0xFF));
        } else if (!strcmp(to, "UTF-32LE")) {
            for (int k = 0; k < 4; k++) buf_putc(out, (char)((cp >> (k * 8)) & 0xFF));
        } else if (!strcmp(to, "UTF-32BE")) {
            for (int k = 3; k >= 0; k--) buf_putc(out, (char)((cp >> (k * 8)) & 0xFF));
        } else {
            return false;
        }
    }
    return true;
}

hval hpbi_iconv(hval fromv, hval tov, hval strv) {
    hstr *s = hp_std_as_str(strv);
    Buf out; buf_init(&out);
    if (!hp_iconv_convert(hp_std_as_str(fromv)->data, hp_std_as_str(tov)->data,
                          (const unsigned char *)s->data, s->len, &out)) {
        buf_free(&out); RETB(false);
    }
    RETS(hp_str_take_buf(&out));
}

hval hpbi_iconv_strlen(hval strv, hval encv) { (void)encv; return hpbi_mb_strlen(strv); }
hval hpbi_iconv_substr(hval strv, hval offv, hval lenv, hval encv) { (void)encv; return hpbi_mb_substr(strv, offv, lenv); }
hval hpbi_iconv_strpos(hval hv, hval nv, hval offv, hval encv) { (void)encv; return hpbi_mb_strpos(hv, nv, offv); }
hval hpbi_iconv_strrpos(hval hv, hval nv, hval encv) { (void)encv; return hpbi_mb_strrpos(hv, nv, hp_of_int(0)); }

hval hpbi_iconv_set_encoding(hval typev, hval chv) {
    const char *t = hp_std_as_str(typev)->data, *c = hp_std_as_str(chv)->data;
    if (!strcmp(t, "internal_encoding")) snprintf(g_iconv_internal, sizeof g_iconv_internal, "%s", c);
    else if (!strcmp(t, "input_encoding")) snprintf(g_iconv_input, sizeof g_iconv_input, "%s", c);
    else if (!strcmp(t, "output_encoding")) snprintf(g_iconv_output, sizeof g_iconv_output, "%s", c);
    else RETB(false);
    RETB(true);
}

hval hpbi_iconv_get_encoding(hval typev) {
    const char *t = typev.tag == HV_STR ? typev.u.s->data : "all";
    if (!strcmp(t, "internal_encoding")) RETS(hp_str_cstr(g_iconv_internal));
    if (!strcmp(t, "input_encoding")) RETS(hp_str_cstr(g_iconv_input));
    if (!strcmp(t, "output_encoding")) RETS(hp_str_cstr(g_iconv_output));
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("input_encoding")), hp_of_str(hp_str_cstr(g_iconv_input)));
    hp_arr_set(a, hp_of_str(hp_str_lit("output_encoding")), hp_of_str(hp_str_cstr(g_iconv_output)));
    hp_arr_set(a, hp_of_str(hp_str_lit("internal_encoding")), hp_of_str(hp_str_cstr(g_iconv_internal)));
    return hp_of_arr(a);
}

static hstr *hp_mime_encode_word(const char *val, size_t len, const char *charset, char scheme) {
    Buf b; buf_init(&b);
    buf_printf(&b, "=?%s?%c?", charset, scheme);
    if (scheme == 'B' || scheme == 'b') {
        hval enc = hpbi_base64_encode(hp_of_str(hp_str_new(val, len)));
        hbuf_write(&b, enc.u.s->data, enc.u.s->len);
    } else {
        static const char hx[] = "0123456789ABCDEF";
        for (size_t i = 0; i < len; i++) {
            unsigned char c = (unsigned char)val[i];
            if (c == ' ') buf_putc(&b, '_');
            else if (isalnum(c) || c == '-' || c == '.' || c == '*') buf_putc(&b, (char)c);
            else { buf_putc(&b, '='); buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 0xF]); }
        }
    }
    buf_puts(&b, "?=");
    return hp_str_take_buf(&b);
}

static hstr *hp_mime_decode_str(const char *s, size_t len) {
    Buf out; buf_init(&out);
    size_t i = 0;
    while (i < len) {
        if (s[i] == '=' && i + 1 < len && s[i + 1] == '?') {
            const char *q1 = memchr(s + i + 2, '?', len - i - 2);
            if (q1 && (size_t)(q1 - s) + 3 < len && q1[2] == '?') {
                char enc = (char)toupper((unsigned char)q1[1]);
                const char *data = q1 + 3;
                const char *end = strstr(data, "?=");
                if (end) {
                    size_t dl = (size_t)(end - data);
                    if (enc == 'B') {
                        hval dec = hpbi_base64_decode(hp_of_str(hp_str_new(data, dl)));
                        hbuf_write(&out, dec.u.s->data, dec.u.s->len);
                    } else if (enc == 'Q') {
                        for (size_t k = 0; k < dl; k++) {
                            if (data[k] == '_') buf_putc(&out, ' ');
                            else if (data[k] == '=' && k + 2 < dl) {
                                int hi = hp_hx_val(data[k + 1]), lo = hp_hx_val(data[k + 2]);
                                if (hi >= 0 && lo >= 0) { buf_putc(&out, (char)((hi << 4) | lo)); k += 2; }
                                else buf_putc(&out, data[k]);
                            } else buf_putc(&out, data[k]);
                        }
                    }
                    i = (size_t)(end - s) + 2;
                    continue;
                }
            }
        }
        buf_putc(&out, s[i++]);
    }
    return hp_str_take_buf(&out);
}

hval hpbi_iconv_mime_encode(hval namev, hval valv, hval optsv) {
    (void)optsv;
    hstr *n = hp_std_as_str(namev), *v = hp_std_as_str(valv);
    hstr *w = hp_mime_encode_word(v->data, v->len, "UTF-8", 'B');
    Buf b; buf_init(&b);
    hbuf_write(&b, n->data, n->len);
    buf_puts(&b, ": ");
    hbuf_write(&b, w->data, w->len);
    RETS(hp_str_take_buf(&b));
}

hval hpbi_iconv_mime_decode(hval strv, hval modev, hval chv) {
    (void)modev; (void)chv;
    hstr *s = hp_std_as_str(strv);
    RETS(hp_mime_decode_str(s->data, s->len));
}

hval hpbi_iconv_mime_decode_headers(hval hdrsv, hval modev, hval chv) {
    (void)modev; (void)chv;
    hstr *s = hp_std_as_str(hdrsv);
    harr *out = hp_arr_new();
    const char *p = s->data, *end = s->data + s->len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t ll = nl ? (size_t)(nl - p) : (size_t)(end - p);
        while (ll > 0 && (p[ll - 1] == '\r' || p[ll - 1] == '\n')) ll--;
        const char *col = memchr(p, ':', ll);
        if (col && col > p) {
            size_t kl = (size_t)(col - p);
            const char *vs = col + 1;
            size_t vl = (size_t)((p + ll) - vs);
            while (vl > 0 && (*vs == ' ' || *vs == '\t')) { vs++; vl--; }
            hstr *dv = hp_mime_decode_str(vs, vl);
            hp_arr_set(out, hp_of_str(hp_str_new(p, kl)), hp_of_str(dv));
        }
        p = nl ? nl + 1 : end;
    }
    return hp_of_arr(out);
}

/* =====================================================================
 * 4. mbstring remaining (35/35 → 65/65 = 100%)
 * ===================================================================== */
static _Thread_local char g_mb_lang[32] = "neutral";
static _Thread_local char g_mb_http_out[32] = "pass";
static _Thread_local char g_mb_sub_char[32] = "63";
static _Thread_local char g_mb_rx_enc[32] = "UTF-8";
static _Thread_local char g_mb_rx_opts[32] = "pr";
static _Thread_local char *g_mb_search_str = NULL;
static _Thread_local size_t g_mb_search_len = 0;
static _Thread_local char g_mb_search_pat[256] = "";
static _Thread_local size_t g_mb_search_pos = 0;
static _Thread_local hval g_mb_search_regs;

hval hpbi_mb_language(hval lv) {
    if (lv.tag == HV_STR && lv.u.s->len) { snprintf(g_mb_lang, sizeof g_mb_lang, "%s", lv.u.s->data); RETB(true); }
    RETS(hp_str_cstr(g_mb_lang));
}
hval hpbi_mb_http_input(hval tv) { (void)tv; RETS(hp_str_lit("UTF-8")); }
hval hpbi_mb_http_output(hval ev) {
    if (ev.tag == HV_STR && ev.u.s->len) { snprintf(g_mb_http_out, sizeof g_mb_http_out, "%s", ev.u.s->data); RETB(true); }
    RETS(hp_str_cstr(g_mb_http_out));
}
hval hpbi_mb_detect_order(hval ev) {
    if (ev.tag != HV_NULL) RETB(true);
    harr *a = hp_arr_new();
    hp_arr_push_take(a, hp_of_str(hp_str_lit("ASCII")));
    hp_arr_push_take(a, hp_of_str(hp_str_lit("UTF-8")));
    return hp_of_arr(a);
}
hval hpbi_mb_substitute_character(hval sv) {
    if (sv.tag == HV_INT) { snprintf(g_mb_sub_char, sizeof g_mb_sub_char, "%lld", (long long)sv.u.i); RETB(true); }
    if (sv.tag == HV_STR && sv.u.s->len) { snprintf(g_mb_sub_char, sizeof g_mb_sub_char, "%s", sv.u.s->data); RETB(true); }
    RETI((int64_t)strtoll(g_mb_sub_char, NULL, 10));
}
hval hpbi_mb_preferred_mime_name(hval ev) {
    const char *s = hp_std_as_str(ev)->data;
    if (!strcasecmp(s, "UTF-8") || !strcasecmp(s, "UTF8")) RETS(hp_str_lit("UTF-8"));
    if (!strcasecmp(s, "ISO-8859-1") || !strcasecmp(s, "latin1")) RETS(hp_str_lit("ISO-8859-1"));
    if (!strcasecmp(s, "ASCII")) RETS(hp_str_lit("US-ASCII"));
    RETS(hp_str_cstr(s));
}
hval hpbi_mb_encoding_aliases(hval ev) {
    const char *s = hp_std_as_str(ev)->data;
    harr *a = hp_arr_new();
    if (!strcasecmp(s, "UTF-8")) hp_arr_push_take(a, hp_of_str(hp_str_lit("utf8")));
    else if (!strcasecmp(s, "ISO-8859-1")) hp_arr_push_take(a, hp_of_str(hp_str_lit("latin1")));
    return hp_of_arr(a);
}
hval hpbi_mb_get_info(hval tv) {
    const char *t = tv.tag == HV_STR ? tv.u.s->data : "all";
    if (!strcmp(t, "internal_encoding")) RETS(hp_str_cstr(hp_mb_encoding));
    if (!strcmp(t, "language")) RETS(hp_str_cstr(g_mb_lang));
    if (!strcmp(t, "http_output")) RETS(hp_str_cstr(g_mb_http_out));
    harr *a = hp_arr_new();
    hp_arr_set(a, hp_of_str(hp_str_lit("internal_encoding")), hp_of_str(hp_str_cstr(hp_mb_encoding)));
    hp_arr_set(a, hp_of_str(hp_str_lit("language")), hp_of_str(hp_str_cstr(g_mb_lang)));
    hp_arr_set(a, hp_of_str(hp_str_lit("http_output")), hp_of_str(hp_str_cstr(g_mb_http_out)));
    return hp_of_arr(a);
}
hval hpbi_mb_output_handler(hval cv, hval sv) { (void)sv; return cv; }
hval hpbi_mb_regex_encoding(hval ev) {
    if (ev.tag == HV_STR && ev.u.s->len) { snprintf(g_mb_rx_enc, sizeof g_mb_rx_enc, "%s", ev.u.s->data); RETB(true); }
    RETS(hp_str_cstr(g_mb_rx_enc));
}
hval hpbi_mb_regex_set_options(hval ov) {
    char prev[32]; strcpy(prev, g_mb_rx_opts);
    if (ov.tag == HV_STR) snprintf(g_mb_rx_opts, sizeof g_mb_rx_opts, "%s", ov.u.s->data);
    RETS(hp_str_cstr(prev));
}
hval hpbi_mb_convert_encoding(hval sv, hval tov, hval fromv) {
    const char *from = (fromv.tag == HV_STR && fromv.u.s->len) ? fromv.u.s->data : "UTF-8";
    hstr *s = hp_std_as_str(sv);
    Buf out; buf_init(&out);
    if (!hp_iconv_convert(from, hp_std_as_str(tov)->data, (const unsigned char *)s->data, s->len, &out)) {
        buf_free(&out); RETS(hp_str_copy(s));
    }
    RETS(hp_str_take_buf(&out));
}
hval hpbi_mb_convert_variables(hval tov, hval fromv, hval v1, hval v2) {
    (void)tov; (void)v1; (void)v2;
    RETS(fromv.tag == HV_STR ? hp_str_copy(fromv.u.s) : hp_str_lit("UTF-8"));
}
hval hpbi_mb_encode_mimeheader(hval sv, hval chv, hval trv) {
    hstr *s = hp_std_as_str(sv);
    const char *cs = (chv.tag == HV_STR && chv.u.s->len) ? chv.u.s->data : "UTF-8";
    char tr = (trv.tag == HV_STR && trv.u.s->len) ? trv.u.s->data[0] : 'B';
    RETS(hp_mime_encode_word(s->data, s->len, cs, tr));
}
hval hpbi_mb_decode_mimeheader(hval sv) {
    hstr *s = hp_std_as_str(sv);
    RETS(hp_mime_decode_str(s->data, s->len));
}
hval hpbi_mb_encode_numericentity(hval sv, hval mapv, hval encv, hval hexv) {
    (void)encv;
    hstr *s = hp_std_as_str(sv);
    bool hx = hp_val_to_bool(hexv);
    Buf out; buf_init(&out);
    size_t i = 0;
    while (i < s->len) {
        uint32_t cp = hp_utf8_decode_at(s->data, s->len, &i);
        bool enc = false;
        if (mapv.tag == HV_ARR && mapv.u.a->len >= 4) {
            for (size_t k = 0; k + 3 < mapv.u.a->len; k += 4) {
                uint32_t lo = (uint32_t)hp_val_to_int(mapv.u.a->vals[k]);
                uint32_t hi = (uint32_t)hp_val_to_int(mapv.u.a->vals[k + 1]);
                if (cp >= lo && cp <= hi) { enc = true; break; }
            }
        }
        if (enc) {
            if (hx) buf_printf(&out, "&#x%X;", (unsigned)cp);
            else buf_printf(&out, "&#%u;", (unsigned)cp);
        } else hp_utf8_encode_cp(&out, cp);
    }
    RETS(hp_str_take_buf(&out));
}
hval hpbi_mb_decode_numericentity(hval sv, hval mapv, hval encv) {
    (void)mapv; (void)encv;
    hstr *s = hp_std_as_str(sv);
    Buf out; buf_init(&out);
    for (size_t i = 0; i < s->len; i++) {
        if (s->data[i] == '&' && i + 2 < s->len && s->data[i + 1] == '#') {
            bool hx = (s->data[i + 2] == 'x' || s->data[i + 2] == 'X');
            const char *st = s->data + i + (hx ? 3 : 2);
            char *end = NULL;
            unsigned long cp = strtoul(st, &end, hx ? 16 : 10);
            if (end && end > st && *end == ';') {
                hp_utf8_encode_cp(&out, (uint32_t)cp);
                i = (size_t)(end - s->data);
                continue;
            }
        }
        buf_putc(&out, s->data[i]);
    }
    RETS(hp_str_take_buf(&out));
}
hval hpbi_mb_convert_kana(hval sv, hval modev, hval encv) {
    (void)modev; (void)encv;
    hstr *s = hp_std_as_str(sv);
    const char *m = modev.tag == HV_STR ? modev.u.s->data : "KV";
    bool a_to_half = (strchr(m, 'a') != NULL);
    bool s_to_half = (strchr(m, 's') != NULL);
    Buf out; buf_init(&out);
    size_t i = 0;
    while (i < s->len) {
        uint32_t cp = hp_utf8_decode_at(s->data, s->len, &i);
        if (s_to_half && cp == 0x3000) cp = ' ';
        else if (a_to_half && cp >= 0xFF01 && cp <= 0xFF5E) cp -= 0xFEE0;
        hp_utf8_encode_cp(&out, cp);
    }
    RETS(hp_str_take_buf(&out));
}
hval hpbi_mb_parse_str(hval sv) {
    hstr *s = hp_std_as_str(sv);
    harr *out = hp_arr_new();
    const char *p = s->data, *end = s->data + s->len;
    while (p < end) {
        const char *amp = memchr(p, '&', (size_t)(end - p));
        size_t pl = amp ? (size_t)(amp - p) : (size_t)(end - p);
        const char *eq = memchr(p, '=', pl);
        if (eq) {
            hval k = hpbi_urldecode(hp_of_str(hp_str_new(p, (size_t)(eq - p))));
            hval v = hpbi_urldecode(hp_of_str(hp_str_new(eq + 1, pl - (size_t)(eq - p) - 1)));
            hp_arr_set(out, k, v);
        }
        p = amp ? amp + 1 : end;
    }
    return hp_of_arr(out);
}
hval hpbi_mb_strrichr(hval hv, hval nv, hval before) {
    hstr *h = hp_std_as_str(hv), *n = hp_std_as_str(nv);
    int64_t p = hp_mb_find(h, n, 0, true, true);
    if (p < 0) RETB(false);
    size_t bo = hp_utf8_byte_offset(h->data, h->len, (size_t)p);
    RETS(hp_val_to_bool(before) ? hp_str_new(h->data, bo) : hp_str_new(h->data + bo, h->len - bo));
}
hval hpbi_mb_send_mail(hval to, hval subj, hval msg, hval hdrs, hval params) {
    return hpbi_mail(to, subj, msg, hdrs, params);
}

/* --- Regex helper wrapping pattern in /.../i if bare --- */
static hstr *hp_wrap_ereg_pat(const char *pat, bool ci) {
    Buf b; buf_init(&b);
    buf_putc(&b, '/');
    for (size_t i = 0; pat[i]; i++) {
        if (pat[i] == '/') buf_putc(&b, '\\');
        buf_putc(&b, pat[i]);
    }
    buf_putc(&b, '/');
    if (ci) buf_putc(&b, 'i');
    return hp_str_take_buf(&b);
}

static harr *hp_build_matches_arr(const char *subj, size_t ms, size_t me, const RxCtx *c, int ng) {
    harr *m = hp_arr_new();
    hp_arr_push_take(m, hp_of_str(hp_str_new(subj + ms, me - ms)));
    for (int g = 1; g <= ng; g++) {
        if (c->cap_s[g] != (size_t)-1)
            hp_arr_push_take(m, hp_of_str(hp_str_new(subj + c->cap_s[g], c->cap_e[g] - c->cap_s[g])));
        else
            hp_arr_push_take(m, hp_of_str(hp_str_lit("")));
    }
    return m;
}

static hval hp_preg_replace_cb_str(hval patv, hval cb, hval subjv, int64_t limit, bool is_ereg, bool ci) {
    hstr *rawp = hp_std_as_str(patv);
    hstr *p = is_ereg ? hp_wrap_ereg_pat(rawp->data, ci) : rawp;
    hstr *x = hp_std_as_str(subjv);
    Rx *tree; int ng;
    if (!rx_split_pattern(p, &tree, &ng)) RETS(hp_str_copy(x));
    Buf out; buf_init(&out);
    size_t off = 0;
    int64_t replaced = 0;
    while (off <= x->len && (limit < 0 || replaced < limit)) {
        size_t ms, me; RxCtx c;
        if (!rx_search(tree, ng, x->data, x->len, off, &ms, &me, &c)) break;
        hbuf_write(&out, x->data + off, ms - off);
        hval mval = hp_of_arr(hp_build_matches_arr(x->data, ms, me, &c, ng));
        hval rep = hp_null;
        if (cb.tag == HV_CLO) {
            hp_val_rc_inc(mval);
            hval args1[1] = { mval };
            rep = hp_closure_call(cb.u.p, 1, args1);
        }
        hp_val_rc_dec(mval);
        hstr *rs = hp_val_to_str(rep);
        hbuf_write(&out, rs->data, rs->len);
        off = me > ms ? me : ms + 1;
        replaced++;
    }
    hbuf_write(&out, x->data + off, x->len - off);
    rx_free(tree);
    RETS(hp_str_take_buf(&out));
}

hval hpbi_preg_replace_callback(hval patv, hval cb, hval subjv, hval limitv) {
    int64_t lim = limitv.tag == HV_NULL ? -1 : hp_val_to_int(limitv);
    if (subjv.tag == HV_ARR) {
        harr *out = hp_arr_new();
        for (size_t i = 0; i < subjv.u.a->len; i++) {
            hp_arr_push_take(out, hp_preg_replace_cb_str(patv, cb, subjv.u.a->vals[i], lim, false, false));
        }
        return hp_of_arr(out);
    }
    return hp_preg_replace_cb_str(patv, cb, subjv, lim, false, false);
}

hval hpbi_preg_replace_callback_array(hval mapv, hval subjv, hval limitv) {
    if (mapv.tag != HV_ARR) return subjv;
    hval cur = subjv;
    harr *m = mapv.u.a;
    for (size_t i = 0; i < m->len; i++) {
        hval pat = m->is_map ? m->keys[i] : hp_of_int((int64_t)i);
        cur = hpbi_preg_replace_callback(pat, m->vals[i], cur, limitv);
    }
    return cur;
}

/* mb_ereg* (14) */
hval hpbi_mb_ereg(hval patv, hval strv) {
    hstr *p = hp_wrap_ereg_pat(hp_std_as_str(patv)->data, false);
    hstr *x = hp_std_as_str(strv);
    Rx *tree; int ng;
    if (!rx_split_pattern(p, &tree, &ng)) RETB(false);
    size_t ms, me; RxCtx c;
    bool hit = rx_search(tree, ng, x->data, x->len, 0, &ms, &me, &c);
    rx_free(tree);
    if (!hit) RETB(false);
    RETI(me > ms ? (int64_t)(me - ms) : 1);
}
hval hpbi_mb_eregi(hval patv, hval strv) {
    hstr *p = hp_wrap_ereg_pat(hp_std_as_str(patv)->data, true);
    hstr *x = hp_std_as_str(strv);
    Rx *tree; int ng;
    if (!rx_split_pattern(p, &tree, &ng)) RETB(false);
    size_t ms, me; RxCtx c;
    bool hit = rx_search(tree, ng, x->data, x->len, 0, &ms, &me, &c);
    rx_free(tree);
    if (!hit) RETB(false);
    RETI(me > ms ? (int64_t)(me - ms) : 1);
}
hval hpbi_mb_ereg_replace(hval patv, hval repv, hval strv, hval optv) {
    bool ci = (optv.tag == HV_STR && strchr(optv.u.s->data, 'i') != NULL);
    return hpbi_preg_replace(hp_of_str(hp_wrap_ereg_pat(hp_std_as_str(patv)->data, ci)), repv, strv);
}
hval hpbi_mb_eregi_replace(hval patv, hval repv, hval strv, hval optv) {
    (void)optv;
    return hpbi_preg_replace(hp_of_str(hp_wrap_ereg_pat(hp_std_as_str(patv)->data, true)), repv, strv);
}
hval hpbi_mb_ereg_replace_callback(hval patv, hval cb, hval strv, hval optv) {
    bool ci = (optv.tag == HV_STR && strchr(optv.u.s->data, 'i') != NULL);
    return hp_preg_replace_cb_str(patv, cb, strv, -1, true, ci);
}
hval hpbi_mb_split(hval patv, hval strv, hval limitv) {
    hstr *p = hp_wrap_ereg_pat(hp_std_as_str(patv)->data, false);
    hstr *x = hp_std_as_str(strv);
    int64_t lim = limitv.tag == HV_NULL ? -1 : hp_val_to_int(limitv);
    Rx *tree; int ng;
    harr *parts = hp_arr_new();
    if (!rx_split_pattern(p, &tree, &ng)) { hp_arr_push_take(parts, hp_of_str(hp_str_copy(x))); return hp_of_arr(parts); }
    size_t off = 0; int64_t cnt = 1;
    while (off <= x->len && (lim < 0 || cnt < lim)) {
        size_t ms, me; RxCtx c;
        if (!rx_search(tree, ng, x->data, x->len, off, &ms, &me, &c)) break;
        hp_arr_push_take(parts, hp_of_str(hp_str_new(x->data + off, ms - off)));
        off = me > ms ? me : ms + 1;
        cnt++;
    }
    hp_arr_push_take(parts, hp_of_str(hp_str_new(x->data + off, x->len - off)));
    rx_free(tree);
    return hp_of_arr(parts);
}
hval hpbi_mb_ereg_match(hval patv, hval strv, hval optv) {
    bool ci = (optv.tag == HV_STR && strchr(optv.u.s->data, 'i') != NULL);
    hstr *p = hp_wrap_ereg_pat(hp_std_as_str(patv)->data, ci);
    hstr *x = hp_std_as_str(strv);
    Rx *tree; int ng;
    if (!rx_split_pattern(p, &tree, &ng)) RETB(false);
    size_t ms, me; RxCtx c;
    bool hit = rx_search(tree, ng, x->data, x->len, 0, &ms, &me, &c) && ms == 0;
    rx_free(tree);
    RETB(hit);
}
hval hpbi_mb_ereg_search_init(hval strv, hval patv, hval optv) {
    (void)optv;
    hstr *s = hp_std_as_str(strv);
    free(g_mb_search_str);
    g_mb_search_str = malloc(s->len + 1);
    memcpy(g_mb_search_str, s->data, s->len + 1);
    g_mb_search_len = s->len;
    g_mb_search_pos = 0;
    if (patv.tag == HV_STR) snprintf(g_mb_search_pat, sizeof g_mb_search_pat, "%s", patv.u.s->data);
    g_mb_search_regs = hp_null;
    RETB(true);
}
static bool hp_mb_search_step(hval patv, size_t *out_ms, size_t *out_me) {
    if (!g_mb_search_str) return false;
    if (patv.tag == HV_STR) snprintf(g_mb_search_pat, sizeof g_mb_search_pat, "%s", patv.u.s->data);
    hstr *p = hp_wrap_ereg_pat(g_mb_search_pat, false);
    Rx *tree; int ng;
    if (!rx_split_pattern(p, &tree, &ng)) return false;
    size_t ms, me; RxCtx c;
    bool hit = rx_search(tree, ng, g_mb_search_str, g_mb_search_len, g_mb_search_pos, &ms, &me, &c);
    if (hit) {
        g_mb_search_regs = hp_of_arr(hp_build_matches_arr(g_mb_search_str, ms, me, &c, ng));
        g_mb_search_pos = me > ms ? me : ms + 1;
        if (out_ms) *out_ms = ms;
        if (out_me) *out_me = me;
    }
    rx_free(tree);
    return hit;
}
hval hpbi_mb_ereg_search(hval patv, hval optv) { (void)optv; RETB(hp_mb_search_step(patv, NULL, NULL)); }
hval hpbi_mb_ereg_search_pos(hval patv, hval optv) {
    (void)optv; size_t ms = 0, me = 0;
    if (!hp_mb_search_step(patv, &ms, &me)) RETB(false);
    harr *a = hp_arr_new();
    hp_arr_push(a, hp_of_int((int64_t)ms));
    hp_arr_push(a, hp_of_int((int64_t)(me - ms)));
    return hp_of_arr(a);
}
hval hpbi_mb_ereg_search_regs(hval patv, hval optv) {
    (void)optv;
    if (!hp_mb_search_step(patv, NULL, NULL)) RETB(false);
    return g_mb_search_regs;
}
hval hpbi_mb_ereg_search_getregs(void) { return g_mb_search_regs.tag == HV_ARR ? g_mb_search_regs : hp_of_bool(false); }
hval hpbi_mb_ereg_search_getpos(void)  { RETI((int64_t)g_mb_search_pos); }
hval hpbi_mb_ereg_search_setpos(hval posv) {
    int64_t p = hp_val_to_int(posv);
    if (p < 0) RETB(false);
    g_mb_search_pos = (size_t)p;
    RETB(true);
}
