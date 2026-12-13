/* bakeoff/hc2/ctxreuse.c: hc v2 test, from the development tree (v10/final/tests/ctxreuse.c), names of the lz6 port. */
/* ctxreuse.c (v10 t_d3): one context reused across block sizes and levels gives the same bytes as a fresh context, and
 * every block round-trips. Covers the strat-6 tree sized to the block (LZ6HC2_ws: clog shrinks for small blocks, grows
 * back for large ones). ctxreuse FILE: blocks of 16 MiB, 64 KiB, 9 MiB, 1 MiB + 1, 16 MiB, 3, 8 MiB, 8 MiB + 1 bytes
 * (FILE's bytes, repeated) at L13, 14, 15, 12, 8, 3, 13 in turn, mixed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const size_t big = 16u << 20; unsigned char* src = malloc(big); FILE* f = fopen(argv[1], "rb"); if (!f) return 2;
    size_t m = fread(src, 1, big, f); fclose(f); if (!m) return 2; for (size_t i = m; i < big; i++) src[i] = src[i % m] ^ (unsigned char)(i >> 23);
    unsigned char *a = malloc(big + 64), *b = malloc(big + 64), *d = malloc(big);
    const size_t sz[] = { 16u << 20, 65536, 9u << 20, (1u << 20) + 1, 16u << 20, 3, 8u << 20, (8u << 20) + 1 };
    const int lv[] = { 13, 14, 15, 12, 8, 3, 13 };
    LZ6HC2_cctx* w = LZ6HC2_cctx_create(); int bad = 0, k = 0;
    for (int r = 0; r < 2; r++) for (int i = 0; i < 8; i++, k++) {
        const int L = lv[k % 7]; const size_t n = sz[i]; const unsigned char* s = src + (k * 4099u) % 4096;
        size_t ca = LZ6HC2_compress_ctx(w, L, s, n - (k * 4099u) % 4096 * (n == big), a, big + 64);
        size_t nn = n - (k * 4099u) % 4096 * (n == big);
        size_t cb = LZ6HC2_compress_once(L, s, nn, b, big + 64);
        long dn = LZ6HC2_decompress(a, ca, d, nn);
        int ok = ca && ca == cb && !memcmp(a, b, ca) && dn == (long)nn && !memcmp(d, s, nn);
        printf("L%-2d n %9zu -> %9zu %s\n", L, nn, ca, ok ? "ok" : "MISMATCH"); bad += !ok;
    }
    LZ6HC2_cctx_free(w); free(src); free(a); free(b); free(d);
    printf("%s ctxreuse: %d failures\n", bad ? "FAIL" : "ok  ", bad); fflush(stdout); return bad != 0;
}
