/* decchk.c: checks one vector of bakeoff/hc2vec with two decoders, the library (LZ6_decompress_hc2_exact, and
 * LZ6_decompress_hc2 with the exact capacity) and the independent reference decoder jref.c.
 *   decchk BLOCK ORIG       a valid block: every decoder must produce ORIG exactly        -> "OK <bytes>"
 *   decchk BLOCK -size N    a block to reject when decoded to N bytes: every decoder must reject it -> "OK rejects"
 * Anything else prints "FAIL: ..." and exits 1. Buffers are exact-size heap copies (useful under ASAN). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lz6hc2.h"
long jref_decompress(const void* src, size_t cn, void* dst, size_t n);
static char* rf(const char* fn, size_t* n) {
    FILE* f = fopen(fn, "rb"); long s; char* b;
    if (!f) { printf("FAIL: cannot open %s\n", fn); exit(1); }
    fseek(f, 0, SEEK_END); s = ftell(f); fseek(f, 0, SEEK_SET);
    b = (char*)malloc(s ? (size_t)s : 1);
    if (!b || fread(b, 1, (size_t)s, f) != (size_t)s) { printf("FAIL: cannot read %s\n", fn); exit(1); }
    fclose(f); *n = (size_t)s; return b;
}
int main(int argc, char** argv) {
    size_t cn, n; char* blk; char* orig = NULL; char *d1, *d2, *d3; long a, b, c; int valid;
    if (argc != 3 && !(argc == 4 && !strcmp(argv[2], "-size"))) { fprintf(stderr, "usage: decchk BLOCK ORIG | decchk BLOCK -size N\n"); return 2; }
    blk = rf(argv[1], &cn);
    if (argc == 3) { orig = rf(argv[2], &n); valid = 1; } else { n = (size_t)strtoul(argv[3], NULL, 10); valid = 0; }
    d1 = (char*)malloc(n ? n : 1); d2 = (char*)malloc(n ? n : 1); d3 = (char*)malloc(n ? n : 1);
    if (!d1 || !d2 || !d3) { printf("FAIL: out of memory\n"); return 1; }
    a = LZ6_decompress_hc2_exact(blk, d1, (int)cn, (int)n);
    c = LZ6_decompress_hc2(blk, d3, (int)cn, (int)n);
    b = jref_decompress(blk, cn, d2, n);
    if (valid) {
        if (a != (long)n || memcmp(d1, orig, n)) { printf("FAIL: LZ6_decompress_hc2_exact returned %ld\n", a); return 1; }
        if (c != (long)n || memcmp(d3, orig, n)) { printf("FAIL: LZ6_decompress_hc2 returned %ld\n", c); return 1; }
        if (b != (long)n || memcmp(d2, orig, n)) { printf("FAIL: jref returned %ld\n", b); return 1; }
        if (LZ6_getDecodedSize_hc2(blk, (int)cn) != (int)n) { printf("FAIL: LZ6_getDecodedSize_hc2 says %d\n", LZ6_getDecodedSize_hc2(blk, (int)cn)); return 1; }
        printf("OK %zu\n", n);
    } else {
        if (a >= 0) { printf("FAIL: LZ6_decompress_hc2_exact accepted it (%ld)\n", a); return 1; }
        if (c >= 0 && c == (long)n) { printf("FAIL: LZ6_decompress_hc2 accepted it (%ld)\n", c); return 1; }
        if (b >= 0) { printf("FAIL: jref accepted it (%ld)\n", b); return 1; }
        printf("OK rejects\n");
    }
    free(blk); free(orig); free(d1); free(d2); free(d3);
    return 0;
}
