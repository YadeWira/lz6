/* rt.c (bakeoff/hc2): round trip and checksums for the cross-architecture check.
 *   rt LEVELS FILE...     LEVELS = "1..15" or "1,4,9"
 * Each file is cut into 16 MiB blocks (as the harness), every block compressed with one reused context, decoded from
 * an exact-size copy into an exact-size buffer, and compared. Prints per file and level: total compressed size, FNV-1a
 * 64 of the compressed blocks (in order), ok/FAIL. The output must be identical on every architecture. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lz6hc2_internal.h"
typedef unsigned char u8;
static u8* rf(const char* f, size_t* n) {
    FILE* h = fopen(f, "rb"); if (!h) { perror(f); exit(2); }
    fseek(h, 0, SEEK_END); long s = ftell(h); fseek(h, 0, SEEK_SET);
    u8* b = malloc((size_t)s + 1); if (fread(b, 1, (size_t)s, h) != (size_t)s) exit(2); fclose(h); *n = (size_t)s; return b;
}
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: rt LEVELS FILE...\n"); return 2; }
    int lv[32], nl = 0; const char* p = argv[1];
    while (*p && nl < 32) { char* e; long a = strtol(p, &e, 10), b = a; if (e[0] == '.' && e[1] == '.') b = strtol(e + 2, &e, 10);
        for (long l = a; l <= b && nl < 32; l++) lv[nl++] = (int)l;
        if (*e && *e != ',') break;
        p = *e == ',' ? e + 1 : e; }
    const size_t bs = 16u << 20; int bad = 0;
    LZ6HC2_cctx* c = LZ6HC2_cctx_create();
    u8* cb = malloc(LZ6HC2_bound(bs)); u8* db = malloc(bs);
    for (int a = 2; a < argc; a++) {
        size_t n; u8* s = rf(argv[a], &n); const char* nm = strrchr(argv[a], '/'); nm = nm ? nm + 1 : argv[a];
        for (int i = 0; i < nl; i++) {
            unsigned long long h = 1469598103934665603ULL; size_t tot = 0; int ok = 1;
            for (size_t o = 0; o < n || (n == 0 && o == 0); o += bs) {
                size_t bn = n - o < bs ? n - o : bs;
                size_t cn = LZ6HC2_compress_ctx(c, lv[i], s + o, bn, cb, LZ6HC2_bound(bn));
                if (!cn) { ok = 0; break; }
                for (size_t j = 0; j < cn; j++) h = (h ^ cb[j]) * 1099511628211ULL;
                tot += cn;
                u8* x = malloc(cn); memcpy(x, cb, cn); u8* y = malloc(bn ? bn : 1);
                long r = LZ6HC2_decompress(x, cn, y, bn);
                if (r != (long)bn || memcmp(y, s + o, bn)) ok = 0;
                free(x); free(y);
                if (n == 0) break;
            }
            printf("%s L%d %zu %016llx %s\n", nm, lv[i], tot, h, ok ? "ok" : "FAIL");
            fflush(stdout);
            bad |= !ok;
        }
        free(s);
    }
    LZ6HC2_cctx_free(c); free(cb); free(db);
    return bad;
}
