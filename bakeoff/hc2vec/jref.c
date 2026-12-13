/* jref.c (judge): an independent hc v2 block decoder written only from lz6_HC2_format.md (sections 1-7), byte by byte,
 * every check explicit. Used as the oracle of the differential fuzzer and of the crafted blocks.
 * long jref_decompress(src, cn, dst, n): n, or -1 (invalid). */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef struct { unsigned nll, nml, llb, mm, osz, kind; } jk;
/* lz6_HC2_format.md section 4 table: kind order rep0 rep1 o8 o16 o24 */
static const jk JK[5] = { {4,16,1,3,0,0}, {4,8,0,3,0,1}, {4,8,0,3,1,2}, {4,16,0,4,2,3}, {4,16,0,5,3,4} };
static int jdecode_token(unsigned t, const jk** k, unsigned* a, unsigned* b) {
    unsigned base = 0;
    for (int i = 0; i < 5; i++) { unsigned cnt = JK[i].nll * JK[i].nml;
        if (t < base + cnt) { *k = &JK[i]; *a = (t - base) / JK[i].nml; *b = (t - base) % JK[i].nml; return 0; }
        base += cnt; }
    return -1;
}
typedef struct { const uint8_t* p; const uint8_t* e; } jrd;
static int jvar(jrd* r, uint64_t* v) {
    uint64_t x = 0;
    for (int i = 0; i < 5; i++) {
        if (r->p >= r->e) return -1;
        unsigned b = *r->p++;
        if (i == 4) { if (b & 0x80) return -1; if (b & 0x70) return -1; }
        x |= (uint64_t)(b & 127) << (7 * i);
        if (!(b & 128)) { if (x >= ((uint64_t)1 << 32)) return -1; *v = x; return 0; }
    }
    return -1;
}
static int jbyte(jrd* r, unsigned* v) { if (r->p >= r->e) return -1; *v = *r->p++; return 0; }
static int jext(jrd* r, uint64_t* v) {
    unsigned x; if (jbyte(r, &x)) return -1;
    if (x < 255) { *v = x; return 0; }
    unsigned b0, b1, b2; if (jbyte(r, &b0) || jbyte(r, &b1) || jbyte(r, &b2)) return -1;
    *v = 255 + (b0 | b1 << 8 | (uint64_t)b2 << 16); return 0;
}
long jref_decompress(const void* src, size_t cn, void* dst_, size_t n) {
    const uint8_t* s = (const uint8_t*)src; uint8_t* dst = (uint8_t*)dst_;
    if (cn == 0) return -1;
    if (s[0] == 0) { if (cn != n + 1) return -1; if (n) memcpy(dst, s + 1, n); return (long)n; }
    if (s[0] != 1) return -1;
    jrd in = { s + 1, s + cn }; uint64_t osize;
    if (jvar(&in, &osize) || osize != n) return -1;
    uint64_t pos = 0, rep0 = 1, rep1 = 1;
    while (pos < osize) {
        uint64_t h; if (jvar(&in, &h)) return -1;
        uint64_t len = h >> 1;
        if (len == 0 || len > osize - pos) return -1;
        if (h & 1) {
            if (len > (uint64_t)(in.e - in.p)) return -1;
            memcpy(dst + pos, in.p, (size_t)len); in.p += len; pos += len; continue;
        }
        uint64_t nseq, slen, llen;
        if (jvar(&in, &nseq) || jvar(&in, &slen) || jvar(&in, &llen)) return -1;
        if (nseq + slen + llen > (uint64_t)(in.e - in.p)) return -1;
        const uint8_t* tk = in.p; jrd sd = { tk + nseq, tk + nseq + slen }; jrd lt = { sd.e, sd.e + llen };
        in.p = lt.e;
        uint64_t segend = pos + len;
        for (uint64_t i = 0; i < nseq; i++) {
            const jk* k = JK; unsigned a = 0, b = 0; if (jdecode_token(tk[i], &k, &a, &b)) return -1;
            uint64_t off;
            if (k->osz) { off = 0; for (unsigned j = 0; j < k->osz; j++) { unsigned x; if (jbyte(&sd, &x)) return -1; off |= (uint64_t)x << (8 * j); }
                rep1 = rep0; rep0 = off; }
            else if (k->kind == 1) { off = rep1; rep1 = rep0; rep0 = off; }
            else off = rep0;
            uint64_t ll = k->llb + a, ml = k->mm + b, x;
            if (a == k->nll - 1) { if (jext(&sd, &x)) return -1; ll += x; }
            if (b == k->nml - 1) { if (jext(&sd, &x)) return -1; ml += x; }
            if (ll > (uint64_t)(lt.e - lt.p) || ll > segend - pos) return -1;
            memcpy(dst + pos, lt.p, (size_t)ll); lt.p += ll; pos += ll;
            if (off == 0 || off > pos) return -1;
            if (ml > segend - pos) return -1;
            for (uint64_t j = 0; j < ml; j++) { dst[pos] = dst[pos - off]; pos++; }
        }
        if (sd.p != sd.e) return -1;
        uint64_t tl = (uint64_t)(lt.e - lt.p);
        if (tl != segend - pos) return -1;
        memcpy(dst + pos, lt.p, (size_t)tl); pos += tl;
    }
    if (in.p != in.e) return -1;
    return (long)n;
}
