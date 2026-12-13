/* bakeoff/hc2/test_mt.c: hc v2 test, from the development tree (v10/final/tests/test_mt.c), names of the lz6 port. */
/* test_mt.c: reentrancy. 8 threads each compress (own context) and decode slices at every level, concurrently, and
 * compare with the output of a single-threaded pass. Build with -fsanitize=thread (build.sh tests). */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
typedef unsigned char u8;
enum { NT = 8, N = 200000 };
static u8 src[NT][N]; static u8 ref[NT][16][N + 16]; static size_t refn[NT][16]; static int bad;
static void gen(u8* p, size_t n, unsigned seed) { unsigned x = seed; for (size_t i = 0; i < n; i++) { x = x * 1103515245u + 12345u; p[i] = i > 64 && (x >> 28) < 12 ? p[i - 1 - (x >> 20) % 64] : (u8)(x >> 24) % 16 + 'a'; } }
static void* run(void* a) {
    int t = (int)(size_t)a; LZ6HC2_cctx* c = LZ6HC2_cctx_create(); u8* d = malloc(N + 16); u8* o = malloc(N);
    for (int l = 1; l <= 15; l++) {
        size_t cn = LZ6HC2_compress_ctx(c, l, src[t], N, d, N + 16);
        if (cn != refn[t][l] || memcmp(d, ref[t][l], cn)) __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED);
        if (LZ6HC2_decompress(d, cn, o, N) != N || memcmp(o, src[t], N)) __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED);
    }
    LZ6HC2_cctx_free(c); free(d); free(o); return 0;
}
int main(void) {
    for (int t = 0; t < NT; t++) { gen(src[t], N, 7u * t + 1); for (int l = 1; l <= 15; l++) refn[t][l] = LZ6HC2_compress_once(l, src[t], N, ref[t][l], N + 16); }
    pthread_t th[NT]; for (int t = 0; t < NT; t++) pthread_create(&th[t], 0, run, (void*)(size_t)t);
    for (int t = 0; t < NT; t++) pthread_join(th[t], 0);
    printf("%s test_mt: %d threads x 15 levels, %d mismatches\n", bad ? "FAIL" : "ok  ", NT, bad); return bad != 0;
}
