/* bakeoff/hc2/test_all.c: hc v2 test, from the development tree (v10/final/tests/test_all.c), names of the lz6 port. */
/* test_all.c (v8 integ, from t_lazy's test_lazy.c): round trips of every parser (strat 0..8) and every level under
 * random and extreme parameters, with one context reused across strategies and sizes (workspace growth, the
 * 3-byte table placed after the chain/tree). Build with -DHC2V_DEBUG (putseq checks every match) and ASAN/UBSan:
 *   gcc -O1 -g -fsanitize=address,undefined -DHC2V_DEBUG -I. tests/test_all.c LZ6HC2_*.c   (see build.sh target tests) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
typedef unsigned char u8;
static unsigned long long rs = 88172645463325252ull;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 11); }
static void gen(u8* p, size_t n, int kind) {
    size_t i = 0;
    while (i < n) {
        int m = kind >= 0 ? kind : (int)(rnd() % 6);
        size_t run = 1 + rnd() % 5000; if (run > n - i) run = n - i;
        if (m == 0) for (size_t j = 0; j < run; j++) p[i + j] = (u8)rnd();
        else if (m == 1) for (size_t j = 0; j < run; j++) p[i + j] = "ACDEFGHIKLMNPQRSTVWY"[rnd() % 20];          /* protein-like */
        else if (m == 2) memset(p + i, (u8)rnd(), run);
        else if (m == 3) for (size_t j = 0; j < run; j++) p[i + j] = i + j >= 300 ? p[i + j - 1 - rnd() % 300] : (u8)rnd();   /* near repeats */
        else if (m == 4) for (size_t j = 0; j < run; j++) p[i + j] = i + j >= 70000 ? p[i + j - 65000 - rnd() % 4] : (u8)(rnd() & 3);   /* far, 4-symbol */
        else for (size_t j = 0; j < run; j++) p[i + j] = (u8)((j * 7) & 0xF0) | (u8)(rnd() & 1);              /* 16-bit-ish samples */
        i += run;
    }
}
int main(int argc, char** argv) {
    int iters = argc > 1 ? atoi(argv[1]) : 300, bad = 0, cnt = 0;
    LZ6HC2_cctx* c = LZ6HC2_cctx_create();
    static const size_t fixed[] = { 0, 1, 15, 16, 17, 23, 24, 25, 40, 64, 255, 256, 257, 4096, 65536, 65537, 200000 };
    for (int it = 0; it < iters; it++) {
        size_t n = it < (int)(sizeof fixed / sizeof *fixed) ? fixed[it] : (rnd() % 4 == 0 ? rnd() % 1200000 : rnd() % 20000);
        int kind = (int)(rnd() % 7) - 1;
        u8* s = malloc(n ? n : 1); gen(s, n, kind);
        for (int v = 0; v < 4; v++) {
            LZ6HC2_params p;
            if (v == 0) LZ6HC2_level_params(1 + (int)(rnd() % 15), &p);
            else {
                LZ6HC2_level_params(1 + (int)(rnd() % 15), &p);
                { static const int ST[4] = { 0, 4, 6, 7 }; p.strat = ST[rnd() % 4]; }   /* the strats lz6 carries */
                p.hlog = 10 + (int)(rnd() % 13); p.clog = 10 + (int)(rnd() % 15);
                p.depth = 1 + (int)(rnd() % 40); p.nice = 4 + (int)(rnd() % 300);
                p.accel = (int)(rnd() % 17); p.lazy = (int)(rnd() % (p.strat == 5 || p.strat >= 7 ? 65 : 3));
                p.pen = (int)(rnd() % (p.strat == 7 ? 512 : p.strat == 4 ? 8192 : p.strat >= 6 ? 256 : 40));   /* strat 6: pen bits 6-7 = decode-cost profiles 0-3 (v9 t_hi); strat 7: bit 8 = second bucket table, strat 4: bit 12 = grid table (2.3) */ if (p.strat == 0) p.depth = 1 + (int)(rnd() % 256); p.hmin = 4 + (int)(rnd() % 5);
                p.sblog = rnd() % 3 ? 17 : (rnd() % 2 ? 0 : 10); p.rawrel = (int)(rnd() % 40); p.rawseq = (int)(rnd() % 40);
            }
            size_t cap = LZ6HC2_bound(n); u8* d = malloc(cap); u8* y = malloc(n ? n : 1);
            size_t cn = LZ6HC2_compress_params(c, &p, s, n, d, cap);
            u8* x = malloc(cn ? cn : 1); memcpy(x, d, cn);
            long r = cn ? LZ6HC2_decompress(x, cn, y, n) : -9;
            /* determinism: a second run (fresh context) gives the same bytes */
            LZ6HC2_cctx* c2 = LZ6HC2_cctx_create(); u8* d2 = malloc(cap);
            size_t cn2 = LZ6HC2_compress_params(c2, &p, s, n, d2, cap);
            cnt++;
            if (r != (long)n || memcmp(s, y, n) || cn2 != cn || memcmp(d, d2, cn)) {
                bad++;
                if (bad < 10) printf("FAIL n %zu kind %d strat %d hlog %d clog %d depth %d nice %d accel %d lazy %d pen %d hmin %d: cn %zu r %ld cn2 %zu\n",
                                     n, kind, p.strat, p.hlog, p.clog, p.depth, p.nice, p.accel, p.lazy, p.pen, p.hmin, cn, r, cn2);
            }
            LZ6HC2_cctx_free(c2); free(d); free(d2); free(x); free(y);
        }
        free(s);
    }
    LZ6HC2_cctx_free(c);
    printf("%s test_all: %d cases, %d failures\n", bad ? "FAIL" : "ok  ", cnt, bad);
    return bad != 0;
}
