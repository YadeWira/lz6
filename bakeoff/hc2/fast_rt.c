/* bakeoff/hc2/fast_rt.c: hc v2 test, from the development tree (v10/final/tests/fast_rt.c), names of the lz6 port. */
/* fast_rt.c: randomized round trip of the fast tier (strat 0) under ASAN+UBSan with LZ6HC2_DEBUG match checks.
 *   fast_rt SEED ITERS FILE...
 * Each iteration: a slice of a random file (or synthetic data: runs, short periods, random, mixtures), random size
 * (0 .. 4 MB, biased small), random strat-0 parameters (hlog 10-16, hmin 5-8, accel 0-8, nice 0-8, scan flags 0-255,
 * sblog 0/10-17, rawrel, rawseq) and the level table's L1-3; compress with a reused context, decode into an exact
 * buffer, compare. Also checks that the specialised copies and the generic copy give the same bytes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
typedef unsigned char u8;
static unsigned long long rs;
static unsigned rnd(void) { rs = rs * 6364136223846793005ULL + 1442695040888963407ULL; return (unsigned)(rs >> 33); }
static u8* rf(const char* f, size_t* n) {
    FILE* h = fopen(f, "rb"); if (!h) { perror(f); exit(2); }
    fseek(h, 0, SEEK_END); long s = ftell(h); fseek(h, 0, SEEK_SET);
    u8* b = malloc((size_t)s + 1); if (fread(b, 1, (size_t)s, h) != (size_t)s) exit(2); fclose(h); *n = (size_t)s; return b;
}
int main(int argc, char** argv) {
    if (argc < 4) return 2;
    rs = strtoull(argv[1], 0, 10); long it = atol(argv[2]); int nf = argc - 3;
    u8** fd = malloc(sizeof(u8*) * nf); size_t* fn = malloc(sizeof(size_t) * nf);
    for (int i = 0; i < nf; i++) fd[i] = rf(argv[3 + i], &fn[i]);
    const size_t MX = 4u << 20; u8* in = malloc(MX); u8* c1 = malloc(LZ6HC2_bound(MX)); u8* c2 = malloc(LZ6HC2_bound(MX));
    LZ6HC2_cctx* cx = LZ6HC2_cctx_create(); LZ6HC2_cctx* cy = LZ6HC2_cctx_create(); long bad = 0;
    for (long k = 0; k < it; k++) {
        size_t n; unsigned sz = rnd() % 8;
        n = sz < 3 ? rnd() % 300 : sz < 6 ? rnd() % 70000 : rnd() % MX;
        unsigned src = rnd() % 4;
        if (src < 2) { int f = rnd() % nf; if (n > fn[f]) n = fn[f]; size_t o = fn[f] > n ? rnd() % (fn[f] - n + 1) : 0; memcpy(in, fd[f] + o, n); }
        else if (src == 2) { unsigned per = 1 + rnd() % 40; for (size_t i = 0; i < n; i++) in[i] = i < per ? (u8)rnd() : (rnd() % 64 ? in[i - per] : (u8)rnd()); }
        else { for (size_t i = 0; i < n; i++) in[i] = (u8)(rnd() % (1 + rnd() % 4 * 60)); }
        LZ6HC2_params p; int lvl = 1 + rnd() % 3; LZ6HC2_level_params(lvl, &p);
        int custom = rnd() % 2;
        if (custom) { p.hlog = 10 + rnd() % 7; p.hmin = 5 + rnd() % 4; p.accel = rnd() % 9; p.nice = rnd() % 9; p.depth = 1 + rnd() % 256; }
        if (rnd() % 2) { int sb = rnd() % 3; p.sblog = sb == 0 ? 0 : sb == 1 ? 10 + rnd() % 8 : 17; p.rawrel = rnd() % 3 ? 0 : rnd() % 64; p.rawseq = rnd() % 3 ? 0 : rnd() % 64; }
        if (getenv("FRT_V")) { fprintf(stderr, "k=%ld n=%zu lvl %d custom %d hlog %d hmin %d acc %d nice %d depth %d sb %d,%d,%d\n", k, n, lvl, custom, p.hlog, p.hmin, p.accel, p.nice, p.depth, p.sblog, p.rawrel, p.rawseq); }
        size_t r1 = LZ6HC2_compress_params(cx, &p, in, n, c1, LZ6HC2_bound(n));
        if (!r1) { printf("FAIL compress k=%ld n=%zu\n", k, n); bad++; continue; }
        u8* dd = malloc(n ? n : 1); u8* cc = malloc(r1); memcpy(cc, c1, r1);
        long d = LZ6HC2_decompress(cc, r1, dd, n);
        if (d != (long)n || memcmp(dd, in, n)) { printf("FAIL roundtrip k=%ld n=%zu lvl %d custom %d\n", k, n, lvl, custom); bad++; }
        if (!custom) {   /* same parameters through LZ6HC2_compress_ctx: must give the same bytes */
            size_t r2 = LZ6HC2_compress_ctx(cy, lvl, in, n, c2, LZ6HC2_bound(n));
            if (p.sblog == 17 && p.rawrel == 0 && p.rawseq == 0 && (r2 != r1 || memcmp(c1, c2, r1))) { printf("FAIL ctx mismatch k=%ld\n", k); bad++; }
        }
        free(dd); free(cc);
    }
    printf("fast_rt seed %s: %ld iterations, %ld failures\n", argv[1], it, bad); fflush(stdout);
    LZ6HC2_cctx_free(cx); LZ6HC2_cctx_free(cy); free(in); free(c1); free(c2);
    for (int i = 0; i < nf; i++) free(fd[i]);
    free(fd); free(fn);
    return bad != 0;
}
