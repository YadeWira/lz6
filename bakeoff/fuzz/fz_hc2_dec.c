/* bakeoff/fuzz/fz_hc2_dec.c: libFuzzer target for hc v2 (from v10/final/tests/lf_dec.c), names of the lz6 port; built by build.sh. */
/* lf_dec.c: libFuzzer target for the hc2v decoder, with a structure-aware mutator.
 * Input: 1 flag byte + one block. The output capacity n is the block's osize (bit 0 of the flags clear), or osize
 * plus a small perturbation (bit 0 set: osize + ((flags >> 1) & 7) - 3), capped at 4 MiB. The block is decoded from
 * an exact-size heap copy into an exact-size heap buffer. Any sanitizer report or a result > n is a bug. v9: the same
 * block is also decoded with LZ6HC2_decompress_cap (capacity n + flags >> 4, its own exact-size buffer), which must agree
 * with LZ6HC2_decompress and LZ6HC2_decoded_size; the mutator uses int64_t for its range checks (UB with a 32-bit long).
 * The custom mutator parses the block (type, osize, segments, LZ stream sizes) and applies one structural change:
 * moves a stream boundary inside an LZ segment, changes a segment length or kind, re-encodes a varint in a longer
 * form, changes osize, inserts a stored segment, splits the side stream, or mutates the bytes of one stream with
 * LLVMFuzzerMutate. A block it cannot parse falls back to LLVMFuzzerMutate on the whole input.
 * Build: bakeoff/fuzz/build.sh. Seeds: t/lf_seed writes real blocks (several levels and files) and the PoCs. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"

#define LF_MAXN (4u << 20)
typedef unsigned char u8;

static int lf_rdvar(const u8** pp, const u8* end, uint32_t* v) {
    const u8* p = *pp; uint32_t r = 0; int sh = 0;
    for (;;) { if (p >= end || sh > 28) return -1; uint32_t b = *p++; r |= (b & 127) << sh; if (!(b & 128)) break; sh += 7; }
    *pp = p; *v = r; return 0;
}
static size_t lf_osize(const u8* d, size_t n) {   /* osize from the block header, or a guess */
    if (n < 2) return 0;
    if (d[1] == 0) return n - 2;
    const u8* p = d + 2; uint32_t v; if (d[1] != 1 || lf_rdvar(&p, d + n, &v)) return n * 4;
    return v;
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size < 1) return 0;
    u8 fl = data[0]; size_t cn = size - 1;
    size_t n = lf_osize(data, size);
    if (n > LF_MAXN) n = LF_MAXN;   /* before the perturbation: osize can be up to 2^32 - 1 (int64_t: -m32 safe) */
    if (fl & 1) { int64_t m = (int64_t)n + ((fl >> 1) & 7) - 3; n = m < 0 ? 0 : (size_t)m; }
    size_t cap = n + (fl >> 4);   /* capacity for LZ6HC2_decompress_cap */
    u8* src = (u8*)malloc(cn ? cn : 1); if (cn) memcpy(src, data + 1, cn);
    u8* dst = (u8*)malloc(n ? n : 1);
    u8* dst2 = (u8*)malloc(cap ? cap : 1);
    long r = LZ6HC2_decompress(src, cn, dst, n);   /* n <= 4 MiB + 4: fits a 32-bit long */
    if (r >= 0 && (size_t)r != n) __builtin_trap();
    long c = LZ6HC2_decompress_cap(src, cn, dst2, cap);
    if (c >= 0 && (size_t)c > cap) __builtin_trap();
    if (r >= 0 && (c != r || memcmp(dst, dst2, n))) __builtin_trap();   /* osize == n <= cap: same block, same bytes */
    if (c >= 0 && LZ6HC2_decoded_size(src, cn) != c) __builtin_trap();
    free(src); free(dst); free(dst2);
    return 0;
}

/* ---------- structure-aware mutator ---------- */
size_t LLVMFuzzerMutate(uint8_t* data, size_t size, size_t maxsize);

typedef struct { uint32_t raw, len, nseq, slen, llen; const u8* p; size_t plen; } lf_seg;   /* p: payload (raw bytes or streams) */
typedef struct { u8 fl, type; uint32_t osize; int nseg; lf_seg seg[64]; const u8* rawp; size_t rawn; } lf_blk;

static int lf_parse(const u8* d, size_t n, lf_blk* b) {
    if (n < 2) return -1;
    const u8* p = d + 2; const u8* e = d + n;
    b->fl = d[0]; b->type = d[1]; b->nseg = 0;
    if (b->type != 1) { b->rawp = p; b->rawn = (size_t)(e - p); return 0; }
    if (lf_rdvar(&p, e, &b->osize)) return -1;
    while (p < e && b->nseg < 64) {
        lf_seg* s = &b->seg[b->nseg]; uint32_t h;
        if (lf_rdvar(&p, e, &h)) return -1;
        s->raw = h & 1; s->len = h >> 1;
        if (s->raw) { if (s->len > (size_t)(e - p)) return -1; s->p = p; s->plen = s->len; p += s->len; }
        else {
            if (lf_rdvar(&p, e, &s->nseq) || lf_rdvar(&p, e, &s->slen) || lf_rdvar(&p, e, &s->llen)) return -1;
            uint64_t t = (uint64_t)s->nseq + s->slen + s->llen; if (t > (uint64_t)(e - p)) return -1;
            s->p = p; s->plen = (size_t)t; p += t;
        }
        b->nseg++;
    }
    return p == e ? 0 : -1;
}
static size_t lf_putvar(u8* o, uint32_t v, int pad) {   /* pad > 0: non-minimal encoding with pad extra bytes */
    size_t i = 0;
    while (v >= 128 || pad > 0) { if (v < 128 && pad > 0) pad--; if (i >= 4) break; o[i++] = (u8)(v | 128); v >>= 7; }
    o[i++] = (u8)(v & 127); return i;
}
static size_t lf_write(const lf_blk* b, u8* o, size_t max, int padwhich) {
    u8 tmp[16]; size_t k = 0; int vi = 0;
#define PUTV(v) do { size_t l_ = lf_putvar(tmp, (v), vi++ == padwhich ? 1 : 0); if (k + l_ > max) return 0; memcpy(o + k, tmp, l_); k += l_; } while (0)
#define PUTM(p, n) do { if (k + (n) > max) return 0; memcpy(o + k, (p), (n)); k += (n); } while (0)
    if (max < 2) return 0;
    o[k++] = b->fl; o[k++] = b->type;
    if (b->type != 1) { PUTM(b->rawp, b->rawn); return k; }
    PUTV(b->osize);
    for (int i = 0; i < b->nseg; i++) {
        const lf_seg* s = &b->seg[i];
        PUTV(s->len << 1 | s->raw);
        if (!s->raw) { PUTV(s->nseq); PUTV(s->slen); PUTV(s->llen); }
        PUTM(s->p, s->plen);
    }
    return k;
#undef PUTV
#undef PUTM
}

static uint64_t lf_rs;
static uint32_t lf_rnd(void) { lf_rs ^= lf_rs << 13; lf_rs ^= lf_rs >> 7; lf_rs ^= lf_rs << 17; return (uint32_t)lf_rs; }

size_t LLVMFuzzerCustomMutator(uint8_t* data, size_t size, size_t maxsize, unsigned int seed) {
    static u8 buf[1 << 24], pay[1 << 24];   /* the fuzzer process is single-threaded */
    lf_blk b; lf_rs = seed * 2654435761ull + 1;
    if (size > sizeof buf || lf_parse(data, size, &b) || b.type != 1 || b.nseg == 0 || (lf_rnd() & 7) == 0)
        return LLVMFuzzerMutate(data, size, maxsize);
    int si = (int)(lf_rnd() % (unsigned)b.nseg); lf_seg* s = &b.seg[si];
    int d = (int)(lf_rnd() % 33) - 16; if (!d) d = 1;
    int pad = -1;
    switch (lf_rnd() % 10) {
    case 0: case 1:   /* move the token/side or side/literal boundary */
        if (s->raw) break;
        if (lf_rnd() & 1) { if ((int64_t)s->nseq + d < 0 || (int64_t)s->slen - d < 0) break; s->nseq += d; s->slen -= d; }
        else { if ((int64_t)s->slen + d < 0 || (int64_t)s->llen - d < 0) break; s->slen += d; s->llen -= d; }
        break;
    case 2:   /* side stream shorter or longer by a few bytes taken from / given to the literals and the length */
        if (s->raw) break;
        if ((int64_t)s->slen + d < 0 || (int64_t)s->llen - d < 0) break;
        s->slen += d; s->llen -= d; s->len += (uint32_t)((int)(lf_rnd() % 7) - 3);
        break;
    case 3:   /* segment length */
        if ((int64_t)s->len + d < 0) break;
        s->len += d;
        if (lf_rnd() & 1) b.osize += d;   /* keep the total consistent */
        break;
    case 4:   /* segment kind */
        if (s->raw) { s->raw = 0; s->nseq = 0; s->slen = 0; s->llen = (uint32_t)s->plen; }
        else { s->raw = 1; s->len = (uint32_t)s->plen; }
        break;
    case 5:   /* a varint in a longer (non-minimal) form */
        pad = (int)(lf_rnd() % (unsigned)(1 + 4 * b.nseg));
        break;
    case 6:   /* osize */
        b.osize += d; b.fl = (u8)((b.fl & ~1) | (lf_rnd() & 1));
        break;
    case 7:   /* insert a stored segment of a few bytes taken from the input */
        if (b.nseg >= 64) break;
        {
            uint32_t len = 1 + lf_rnd() % 64; if (len > size) len = (uint32_t)size;
            memmove(&b.seg[si + 1], &b.seg[si], (size_t)(b.nseg - si) * sizeof b.seg[0]);
            b.nseg++; s = &b.seg[si]; s->raw = 1; s->len = len; s->p = data + (lf_rnd() % (size - len + 1)); s->plen = len;
            b.osize += len;
        }
        break;
    default:  /* mutate the bytes of one stream (tokens, side or literals) of an LZ segment, keeping the sizes */
        if (s->raw || !s->plen) break;
        {
            size_t off[3] = { 0, s->nseq, (size_t)s->nseq + s->slen }, ln[3] = { s->nseq, s->slen, s->llen };
            int w = (int)(lf_rnd() % 3); if (!ln[w]) break;
            memcpy(pay, s->p, s->plen);
            size_t m = LLVMFuzzerMutate(pay + off[w], ln[w], ln[w]);
            if (m != ln[w]) {   /* the stream changed size: shift what follows */
                if (s->plen - ln[w] + m > sizeof pay) break;
                memmove(pay + off[w] + m, s->p + off[w] + ln[w], s->plen - off[w] - ln[w]);
                if (w == 0) s->nseq = (uint32_t)m; else if (w == 1) s->slen = (uint32_t)m; else s->llen = (uint32_t)m;
                s->plen = s->plen - ln[w] + m;
            }
            s->p = pay;
        }
        break;
    }
    size_t k = lf_write(&b, buf, maxsize < sizeof buf ? maxsize : sizeof buf, pad);
    if (!k) return LLVMFuzzerMutate(data, size, maxsize);
    memcpy(data, buf, k);
    return k;
}
