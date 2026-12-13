/* bakeoff/hc2/big.c: hc v2 test, from the development tree (v10/final/tests/big.c), names of the lz6 port. */
/* big.c: blocks larger than 16 MiB (strat 4 falls back to the fast parser there): round trip + size per level.
 *   big FILE [MB] : the first MB MiB of FILE (repeated if shorter) as one block */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
int main(int argc, char** argv) {
    size_t n = (size_t)(argc > 2 ? atoi(argv[2]) : 24) << 20, got = 0; unsigned char* s = malloc(n);
    FILE* f = fopen(argv[1], "rb"); if (!f) return 2;
    while (got < n) { size_t r = fread(s + got, 1, n - got, f); if (!r) { rewind(f); continue; } got += r; } fclose(f);
    size_t cap = LZ6HC2_bound(n); unsigned char* d = malloc(cap); unsigned char* y = malloc(n); int bad = 0;
    for (int l = 1; l <= 15; l++) {
        if (argc > 3 && l != atoi(argv[3])) continue;
        LZ6HC2_params p; LZ6HC2_level_params(l, &p); const char* e = getenv("LZ6HC2_P");
        if (e) sscanf(e, "%d,%d,%d,%d,%d,%d,%d,%d,%d", &p.strat, &p.hlog, &p.clog, &p.depth, &p.nice, &p.accel, &p.lazy, &p.pen, &p.hmin);
        LZ6HC2_cctx* w = LZ6HC2_cctx_create(); size_t cn = LZ6HC2_compress_params(w, &p, s, n, d, cap); LZ6HC2_cctx_free(w); long r = LZ6HC2_decompress(d, cn, y, n);
        int ok = cn && r == (long)n && !memcmp(s, y, n); bad += !ok;
        printf("L%-2d %zu -> %zu %s (r %ld)\n", l, n, cn, ok ? "ok" : "FAIL", r); if (!ok && r == (long)n) { size_t i = 0; while (s[i] == y[i]) i++; printf("  first diff at %zu\n", i); } fflush(stdout);
    }
    return bad != 0;
}
