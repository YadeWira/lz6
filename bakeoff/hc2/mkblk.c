/* mkblk LEVEL IN OUT: compress IN (at most 16 MiB) into one hc v2 block with LZ6_compress_hc2 and write it to OUT.
 * Used by hc2gate.sh (fuzz seeds) and bakeoff/hc2vec/mk.sh. Exit 0 on success. */
#include <stdio.h>
#include <stdlib.h>
#include "lz6hc2.h"
int main(int argc, char** argv) {
    FILE* f; long n; char* s; char* d; int cn, cap; LZ6_hc2ctx_t* c;
    if (argc != 4) { fprintf(stderr, "usage: mkblk LEVEL IN OUT\n"); return 2; }
    f = fopen(argv[2], "rb"); if (!f) { perror(argv[2]); return 2; }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0 || n > LZ6HC2_MAXBLOCK) { fprintf(stderr, "%s: larger than one block\n", argv[2]); return 2; }
    s = (char*)malloc((size_t)n + 1); cap = LZ6_compressBound_hc2((int)n); d = (char*)malloc((size_t)cap);
    if (!s || !d || fread(s, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);
    c = LZ6_createHC2(); if (!c) return 2;
    cn = LZ6_compress_hc2(c, s, d, (int)n, cap, atoi(argv[1]));
    LZ6_freeHC2(c);
    if (cn <= 0) { fprintf(stderr, "compression failed\n"); return 1; }
    f = fopen(argv[3], "wb"); if (!f || fwrite(d, 1, (size_t)cn, f) != (size_t)cn || fclose(f)) { perror(argv[3]); return 2; }
    free(s); free(d); return 0;
}
