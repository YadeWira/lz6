/* bakeoff/fuzz/fz_hc2_diff.c: libFuzzer target for hc v2 (from v8/judge/craft/lf_diff.c), names of the lz6 port; built by build.sh. */
/* lf_diff.c (judge): differential, generator-driven libFuzzer target. The fuzz input drives a generator that builds an
 * hc v2 block that is valid or nearly valid (sequences sized to cross the fast-loop limits: long segments, literal and
 * side streams near their ends, long literal/match extensions, small offsets, matches into stored segments), then
 * optionally corrupts it (stream boundaries, counts, one byte, osize/n). The block is decoded by LZ6HC2_decompress and by
 * jref_decompress (bakeoff/hc2vec/jref.c, written from lz6_HC2_format.md), each from an exact-size heap copy into an exact-size heap
 * buffer. Any sanitizer report, an accept/reject disagreement, or different output is a bug (trap). Also usable as a
 * plain program: lf_diff_main N SEED (in lf_diff_main.c). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "hc2test.h"
long jref_decompress(const void* src, size_t cn, void* dst, size_t n);
typedef unsigned char u8;
typedef struct { const u8* d; size_t n, i; uint64_t x; } rs;
static unsigned rb(rs* r) { if (r->i < r->n) return r->d[r->i++]; r->x ^= r->x << 13; r->x ^= r->x >> 7; r->x ^= r->x << 17; return (unsigned)(r->x >> 24) & 255; }
static unsigned ru(rs* r, unsigned m) { unsigned v = rb(r) | rb(r) << 8 | rb(r) << 16; return m ? v % m : 0; }
typedef struct { u8* b; size_t n, cap; } buf;
static void bp(buf* b, u8 v) { if (b->n == b->cap) { b->cap = b->cap ? 2 * b->cap : 1024; b->b = realloc(b->b, b->cap); } b->b[b->n++] = v; }
static void bv(buf* b, uint64_t v, int pad) { while (v >= 128 || pad > 0) { if (v < 128) pad--; bp(b, (u8)(v | 128)); v >>= 7; } bp(b, (u8)v); }
static void bm(buf* b, const u8* p, size_t n) { for (size_t i = 0; i < n; i++) bp(b, p[i]); }
static const unsigned NLL[5] = {4,4,4,4,4}, NML[5] = {16,8,8,16,16}, LLB[5] = {1,0,0,0,0}, MM[5] = {3,3,3,4,5}, OSZ[5] = {0,0,1,2,3}, BASE[5] = {0,64,96,128,192};
static void ext(buf* s, uint64_t v) { if (v < 255) bp(s, (u8)v); else { v -= 255; bp(s, 255); bp(s, v & 255); bp(s, (v >> 8) & 255); bp(s, (v >> 16) & 255); } }
/* pick a length: mostly small, sometimes near code edges or huge */
static uint64_t plen(rs* r, uint64_t lo, uint64_t room) {
    unsigned m = rb(r) & 15; uint64_t v;
    if (m < 8) v = lo + (rb(r) & 15);
    else if (m < 11) v = lo + rb(r);
    else if (m < 13) v = lo + ru(r, 4096);
    else if (m < 14) v = room;                          /* exactly to the end */
    else if (m < 15) v = room + 1 + (rb(r) & 3);         /* just past the end */
    else v = lo + 255 + (rb(r) & 1 ? 0xFFFFFFu : ru(r, 1u << 20));
    return v;
}
static size_t gen(rs* r, buf* blk, size_t* np) {
    size_t n = (rb(r) & 3) == 0 ? ru(r, 600000) : ru(r, (rb(r) & 1) ? 300 : 9000);
    *np = n; blk->n = 0;
    u8* out = malloc(n + 1);   /* what a valid decode should produce (for building matches nothing needs it) */
    (void)out;
    if ((rb(r) & 31) == 0) { bp(blk, 0); for (size_t i = 0; i < n; i++) bp(blk, rb(r)); free(out); return n; }
    bp(blk, (rb(r) & 63) ? 1 : (u8)rb(r));
    bv(blk, n, (rb(r) & 15) == 0);
    size_t pos = 0; uint64_t r0 = 1, r1 = 1;
    buf tk = {0}, sd = {0}, lt = {0};
    while (pos < n) {
        size_t rem = n - pos, len;
        unsigned m = rb(r) & 7;
        len = m < 4 ? rem : 1 + ru(r, rem < 70000 ? (unsigned)rem : 70000);
        if (len > rem) len = rem;
        if ((rb(r) & 7) == 0) {   /* stored */
            bv(blk, (uint64_t)len << 1 | 1, 0); for (size_t i = 0; i < len; i++) bp(blk, rb(r) & 3);
            pos += len; continue;
        }
        tk.n = sd.n = lt.n = 0;
        size_t sp = pos, se = pos + len; int greedy = (rb(r) & 3) != 0;
        while (sp < se) {
            unsigned k = rb(r) % 5; if (rb(r) & 1) k = (rb(r) & 1) ? 0 : 3;
            uint64_t room = se - sp;
            uint64_t ll = plen(r, LLB[k], room > 0 ? room / 2 : 0);
            if ((rb(r) & 3) == 0) ll = LLB[k] + (rb(r) & 3);
            if (greedy && ll > room) ll = room > LLB[k] ? room - 0 : LLB[k];
            uint64_t p2 = sp + ll; uint64_t off;
            if (k == 0) off = r0; else if (k == 1) off = r1;
            else { unsigned om = rb(r) & 7; uint64_t mx = OSZ[k] == 1 ? 255 : OSZ[k] == 2 ? 65535 : 0xFFFFFF;
                   if (om < 3) off = 1 + (rb(r) & 31); else if (om < 6) off = p2 ? 1 + ru(r, (unsigned)(p2 < mx ? p2 : mx)) : 1;
                   else if (om == 6) off = p2 + (rb(r) & 1); else off = ru(r, (unsigned)mx + 1);
                   if (off > mx) off = mx; }
            uint64_t room2 = p2 <= se ? se - p2 : 0;
            uint64_t ml = plen(r, MM[k], room2);
            if ((rb(r) & 3) == 0) ml = MM[k] + (rb(r) & 31);
            if (greedy && ml > room2 && room2 >= MM[k]) ml = room2;
            if (greedy && (p2 > se || ml < MM[k] || p2 + ml > se || off > p2 || off == 0)) break;   /* cannot fit: end the segment */
            uint64_t a = ll - LLB[k], b = ml - MM[k];
            if (ll < LLB[k] || ml < MM[k]) break;
            unsigned ac = a >= NLL[k] - 1 ? NLL[k] - 1 : (unsigned)a, bc = b >= NML[k] - 1 ? NML[k] - 1 : (unsigned)b;
            bp(&tk, (u8)(BASE[k] + ac * NML[k] + bc));
            for (unsigned j = 0; j < OSZ[k]; j++) bp(&sd, (u8)(off >> (8 * j)));
            if (ac == NLL[k] - 1) ext(&sd, a - ac);
            if (bc == NML[k] - 1) ext(&sd, b - bc);
            size_t lc = ll > 3000000 ? 3000000 : (size_t)ll; for (size_t i = 0; i < lc; i++) bp(&lt, (rb(r) & 1) ? 'a' + (rb(r) & 3) : rb(r));
            if (k >= 2) { r1 = r0; r0 = off; } else if (k == 1) { uint64_t t = r1; r1 = r0; r0 = t; }
            sp = p2 + ml;
            if (!greedy && (rb(r) & 7) == 0) break;
            if (tk.n > 200000) break;
        }
        if (sp < se) { size_t t = se - sp; if (t > 3000000) t = 3000000; for (size_t i = 0; i < t; i++) bp(&lt, rb(r)); }
        /* corruption of the stream sizes */
        int64_t dn = 0, ds = 0, dl = 0, dlen = 0;
        if ((rb(r) & 7) == 0) { unsigned c = rb(r) % 4; int d = (int)(rb(r) % 9) - 4;
            if (c == 0) dn = d; else if (c == 1) ds = d; else if (c == 2) dl = d; else dlen = d; }
        int64_t nt = (int64_t)tk.n + dn, ns = (int64_t)sd.n + ds, nl = (int64_t)lt.n + dl, L = (int64_t)len + dlen;
        if (nt < 0) nt = 0; if (ns < 0) ns = 0; if (nl < 0) nl = 0; if (L < 0) L = 0;
        bv(blk, (uint64_t)L << 1, 0); bv(blk, (uint64_t)nt, 0); bv(blk, (uint64_t)ns, 0); bv(blk, (uint64_t)nl, (rb(r) & 31) == 0);
        /* the streams are concatenated; size changes just move the boundaries */
        buf all = {0}; bm(&all, tk.b, tk.n); bm(&all, sd.b, sd.n); bm(&all, lt.b, lt.n);
        size_t want = (size_t)(nt + ns + nl);
        for (size_t i = 0; i < want; i++) bp(blk, i < all.n ? all.b[i] : (u8)rb(r));
        free(all.b);
        pos += len;
        if ((rb(r) & 63) == 0) break;
    }
    free(tk.b); free(sd.b); free(lt.b); free(out);
    if ((rb(r) & 15) == 0 && blk->n > 1) { size_t i = ru(r, (unsigned)blk->n); blk->b[i] ^= (u8)(1 + rb(r) % 255); }
    if ((rb(r) & 31) == 0) blk->n += rb(r) & 3 ? 0 : 0, bp(blk, rb(r));
    if ((rb(r) & 31) == 0 && blk->n) blk->n--;
    if ((rb(r) & 15) == 0) { int d = (int)(rb(r) % 5) - 2; if ((long)*np + d >= 0) *np += d; }
    return *np;
}
static uint64_t g_acc, g_rej, g_runs;
int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    rs r = { data, size, 0, 0x9E3779B97F4A7C15ull ^ size }; for (size_t i = 0; i < size && i < 64; i++) r.x = r.x * 1099511628211ull ^ data[i];
    buf blk = {0}; size_t n; gen(&r, &blk, &n);
    u8* s1 = malloc(blk.n ? blk.n : 1); memcpy(s1, blk.b, blk.n);
    u8* d1 = malloc(n ? n : 1); u8* d2 = malloc(n ? n : 1);
    memset(d1, 0x11, n); memset(d2, 0x22, n);
    long a = LZ6HC2_decompress(s1, blk.n, d1, n);
    long b = jref_decompress(s1, blk.n, d2, n);
    g_runs++; if (b >= 0) g_acc++; else g_rej++;
    if ((a < 0) != (b < 0) || (a >= 0 && (a != b || memcmp(d1, d2, n)))) {
        fprintf(stderr, "DIFF: hc2v %ld jref %ld n %zu cn %zu\n", a, b, n, blk.n);
        FILE* f = fopen("diff_block.bin", "wb"); if (f) { fwrite(blk.b, 1, blk.n, f); fclose(f); }
        __builtin_trap();
    }
    free(s1); free(d1); free(d2); free(blk.b);
    return 0;
}
#ifdef LF_MAIN
int main(int argc, char** argv) {
    unsigned long N = argc > 1 ? strtoul(argv[1], 0, 10) : 10000, seed = argc > 2 ? strtoul(argv[2], 0, 10) : 1;
    uint64_t x = seed * 0x9E3779B97F4A7C15ull + 1; u8 d[256];
    for (unsigned long i = 0; i < N; i++) { size_t L = 1 + (x >> 33) % 256; for (size_t j = 0; j < L; j++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; d[j] = (u8)(x >> 32); }
        LLVMFuzzerTestOneInput(d, L); }
    printf("runs %llu accepted %llu rejected %llu\n", (unsigned long long)g_runs, (unsigned long long)g_acc, (unsigned long long)g_rej);
    return 0;
}
#endif
