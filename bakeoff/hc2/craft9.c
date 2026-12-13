/* bakeoff/hc2/craft9.c: hc v2 test, from the development tree (v9/judge/craft/craft9.c), names of the lz6 port. */
/* craft.c (judge): hand-crafted hc v2 blocks aimed at the decoder's fast loop limits and checked paths. Each block is
 * decoded by LZ6HC2_decompress and by jref (lz6_HC2_format.md oracle) from exact-size heap buffers (ASAN/UBSan builds: craft,
 * craft_m32). A case passes when both agree, the result matches the expected one (when given) and no sanitizer fires.
 * Also a sweep: every short block built from sequences placed at the fast-loop limits. Usage: craft [-w DIR] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "hc2test.h"
long jref_decompress(const void* src, size_t cn, void* dst, size_t n);
typedef unsigned char u8;
typedef struct { u8* b; size_t n, cap; } buf;
static void bp(buf* b, u8 v) { if (b->n == b->cap) { b->cap = b->cap ? 2 * b->cap : 1024; b->b = realloc(b->b, b->cap); } b->b[b->n++] = v; }
static void bv(buf* b, uint64_t v) { while (v >= 128) { bp(b, (u8)(v | 128)); v >>= 7; } bp(b, (u8)v); }
static void braw(buf* b, const void* p, size_t n) { for (size_t i = 0; i < n; i++) bp(b, ((const u8*)p)[i]); }
static void bfill(buf* b, u8 v, size_t n) { for (size_t i = 0; i < n; i++) bp(b, v); }
static const unsigned NLL[5] = {4,4,4,4,4}, NML[5] = {16,8,8,16,16}, LLB[5] = {1,0,0,0,0}, MM[5] = {3,3,3,4,5}, OSZ[5] = {0,0,1,2,3}, BASE[5] = {0,64,96,128,192};
static void ext(buf* s, uint64_t v) { if (v < 255) bp(s, (u8)v); else { v -= 255; bp(s, 255); bp(s, v & 255); bp(s, (v >> 8) & 255); bp(s, (v >> 16) & 255); } }
/* LZ segment builder */
typedef struct { buf tk, sd, lt; } seg;
static void sq(seg* g, int k, uint64_t ll, uint64_t ml, uint64_t off, u8 litbyte) {
    uint64_t a = ll - LLB[k], b = ml - MM[k];
    unsigned ac = a >= NLL[k] - 1 ? NLL[k] - 1 : (unsigned)a, bc = b >= NML[k] - 1 ? NML[k] - 1 : (unsigned)b;
    bp(&g->tk, (u8)(BASE[k] + ac * NML[k] + bc));
    for (unsigned j = 0; j < OSZ[k]; j++) bp(&g->sd, (u8)(off >> (8 * j)));
    if (ac == NLL[k] - 1) ext(&g->sd, a - ac);
    if (bc == NML[k] - 1) ext(&g->sd, b - bc);
    if (ll < 100000000) bfill(&g->lt, litbyte, ll);
}
static void segout(buf* blk, seg* g, uint64_t len, long dn, long ds, long dl) {
    bv(blk, len << 1); bv(blk, g->tk.n + dn); bv(blk, g->sd.n + ds); bv(blk, g->lt.n + dl);
    braw(blk, g->tk.b, g->tk.n); braw(blk, g->sd.b, g->sd.n); braw(blk, g->lt.b, g->lt.n);
    free(g->tk.b); free(g->sd.b); free(g->lt.b); memset(g, 0, sizeof *g);
}
static int fails, runs, nvalid; static const char* wdir;
/* expect: 1 valid, 0 invalid, -1 either (only agreement checked) */
static void check(const char* name, buf* blk, size_t n, int expect) {
    u8* s = malloc(blk->n ? blk->n : 1); memcpy(s, blk->b, blk->n);
    u8* d1 = malloc(n ? n : 1); u8* d2 = malloc(n ? n : 1);
    long a = LZ6HC2_decompress(s, blk->n, d1, n), b = jref_decompress(s, blk->n, d2, n);
    int bad = (a < 0) != (b < 0) || (a >= 0 && memcmp(d1, d2, n)) || (expect >= 0 && (a >= 0) != expect);
    runs++; if (a >= 0) nvalid++;
    if (bad || name[0] != '.') printf("%-4s %-60s hc2v %ld jref %ld (n %zu cn %zu)\n", bad ? "FAIL" : "ok", name, a, b, n, blk->n);
    if (bad) fails++;
    if (wdir && name[0] != '.') { char p[512]; snprintf(p, sizeof p, "%s/%s.bin", wdir, name); FILE* f = fopen(p, "wb"); if (f) { fwrite(s, 1, blk->n, f); fclose(f); } }
    free(s); free(d1); free(d2); blk->n = 0;
}
static void hdr(buf* b, size_t n) { b->n = 0; bp(b, 1); bv(b, n); }
/* craft9.c (judge, v9): sweep aimed at the v9 fast-loop change (one test x <= mlt for "no 255 escape and ml <= 32",
 * ml extension byte read as sd[-1] after sd += adv, the escape u24 read afterwards). For each kind with its extended
 * ml code, extension values around mlt and the escape, with and without an (escaped) ll extension, with rep0/offset
 * around 1..20, 16 and pos, with prefixes that place the target in the fast loop and near its exit, and segment
 * lengths L-1, L, L+1 and side/literal stream count shifts. Every block: hc2v vs jref, ASAN/UBSan. */
static uint64_t g_pos;
static void sqp(seg* g, int k, uint64_t ll, uint64_t ml, uint64_t off, u8 lb) { sq(g, k, ll, ml, off, lb); g_pos += ll + ml; }
int main(void) {
    buf B = {0}; seg g = {0}; char nm[160];
    static const unsigned X[] = { 0, 1, 2, 10, 11, 12, 13, 14, 15, 16, 17, 20, 28, 29, 30, 100, 253, 254, 255, 256, 257, 300, 1000, 70000 };
    static const unsigned OFF[] = { 1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 31, 32, 33, 0 /* = pos */, 999999 /* pos + 1 */ };
    static const unsigned PRE[] = { 0, 1, 3, 20, 60 };
    static const unsigned LLX[] = { 0, 1, 2, 300 };   /* 0: no ll extension; else ll = 3 + LLX - 1 with ll code 3 */
    static const unsigned TAIL[] = { 0, 1, 5, 40, 300 };
    for (int k = 0; k < 5; k++) for (unsigned xi = 0; xi < sizeof X / 4; xi++) for (unsigned oi = 0; oi < sizeof OFF / 4; oi++)
    for (unsigned pi = 0; pi < sizeof PRE / 4; pi++) for (unsigned li = 0; li < sizeof LLX / 4; li++) for (unsigned ti = 0; ti < sizeof TAIL / 4; ti++) {
        g_pos = 0;
        /* first sequence: 40 literals, o16 offset 20 ml 10 (pos 50) */
        sqp(&g, 3, 40, 10, 20, 'a');
        for (unsigned i = 0; i < PRE[pi]; i++) sqp(&g, i & 1 ? 1 : 2, 2 + (i % 5), 4 + (i % 9), 9 + (i % 7), (u8)('b' + i % 3));
        /* set rep0 = target offset for the rep kinds through an o24 sequence */
        uint64_t off = OFF[oi] == 0 ? 0 : OFF[oi] == 999999 ? 1 : OFF[oi];
        uint64_t ll = LLX[li] ? (k == 0 ? 1 : 0) + 3 + LLX[li] - 1 : (k == 0 ? 1 : 0) + 1;
        uint64_t ml = MM[k] + NML[k] - 1 + X[xi];
        if (k <= 1) {   /* rep0 / rep1: an o24 sequence sets the offset (and for rep1 one more o16 sets rep0 = 25) */
            uint64_t o2 = OFF[oi] == 0 ? g_pos + 4 : OFF[oi] == 999999 ? g_pos + 5 : off;
            sqp(&g, 4, 4, 6, o2, 'r');
            if (k == 1) sqp(&g, 3, 1, 5, 25, 's');
        } else {
            uint64_t p0 = g_pos + ll; off = OFF[oi] == 0 ? p0 : OFF[oi] == 999999 ? p0 + 1 : off;
            if (k == 2 && off > 255) off = 255; if (k == 3 && off > 65535) off = 65535;
        }
        sqp(&g, k, ll, ml, off, 't');
        for (unsigned i = 0; i < TAIL[ti]; i++) sqp(&g, i % 3 == 0 ? 0 : 3, 1 + (i % 4), 4 + (i % 20), 30 + i % 11, 'u');
        size_t tl = 70 + (xi * 7 + oi) % 50; bfill(&g.lt, 'z', tl); g_pos += tl;
        for (int dl = -1; dl <= 1; dl++) for (int ds = -1; ds <= 1; ds++) {
            if (dl && ds) continue;
            seg h = {0}; braw(&h.tk, g.tk.b, g.tk.n); braw(&h.sd, g.sd.b, g.sd.n); braw(&h.lt, g.lt.b, g.lt.n);
            size_t L = (size_t)g_pos + dl; if (L == 0 || g_pos > (16u << 20)) { free(h.tk.b); free(h.sd.b); free(h.lt.b); continue; }
            hdr(&B, L); segout(&B, &h, L, 0, ds, -ds);
            snprintf(nm, sizeof nm, ".k%d x%u o%u p%u l%u t%u dl%d ds%d", k, X[xi], OFF[oi], PRE[pi], LLX[li], TAIL[ti], dl, ds);
            check(nm, &B, L, -1);
        }
        free(g.tk.b); free(g.sd.b); free(g.lt.b); memset(&g, 0, sizeof g);
    }
    printf("craft9: %d blocks (%d valid), %d failures\n", runs, nvalid, fails);
    return fails != 0;
}
