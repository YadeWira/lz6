/* hc2fuzz N BLOCK...: mutation fuzz of hc v2 blocks (bakeoff/seqgate.sh style). Each iteration takes one of the valid
 * blocks (a file holds one block as LZ6_compress_hc2 writes it), mutates it (bit flips, truncation, random runs,
 * the header and varint fields, a byte inserted or removed, a size field set to a limit) and decodes the mutant from an
 * EXACT-size heap copy into an EXACT-size heap destination, so ASAN sees any read past the block and any write past the
 * output. Three decoders must agree on every mutant:
 *   LZ6_decompress_hc2_exact(n)  with n = the original's size, and with n = the size the mutant's header declares;
 *   LZ6_decompress_hc2(cap)      capacity = that size;
 *   jref_decompress              the independent reference decoder (bakeoff/hc2vec/jref.c, from lz6_HC2_format.md).
 * Agreement = same verdict (valid / invalid) and, when valid, the same output bytes. Exit 0 = no disagreement. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "lz6hc2.h"
long jref_decompress(const void* src, size_t cn, void* dst, size_t n);

static uint64_t st = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void) { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return st; }

static uint8_t* rf(const char* fn, size_t* n) {
    FILE* f = fopen(fn, "rb"); long s; uint8_t* b;
    if (!f) { perror(fn); exit(2); }
    fseek(f, 0, SEEK_END); s = ftell(f); fseek(f, 0, SEEK_SET);
    b = (uint8_t*)malloc((size_t)s + 1);
    if (!b || fread(b, 1, (size_t)s, f) != (size_t)s) exit(2);
    fclose(f); *n = (size_t)s; return b;
}

/* decode m (exact-size copy) with every decoder for an output of n bytes; returns 0 if they agree */
static int check(const uint8_t* m, size_t len, size_t n, long* verdict) {
    uint8_t* e = (uint8_t*)malloc(len ? len : 1);
    uint8_t* d1 = (uint8_t*)malloc(n ? n : 1); uint8_t* d2 = (uint8_t*)malloc(n ? n : 1); uint8_t* d3 = (uint8_t*)malloc(n ? n : 1);
    long a, b, c; int bad = 0;
    memcpy(e, m, len);
    a = LZ6_decompress_hc2_exact((const char*)e, (char*)d1, (int)len, (int)n);
    b = jref_decompress(e, len, d2, n);
    c = LZ6_decompress_hc2((const char*)e, (char*)d3, (int)len, (int)n);   /* capacity n: decodes iff the block says n (or less) */
    if ((a < 0) != (b < 0)) bad = 1;
    else if (a >= 0 && (a != (long)n || memcmp(d1, d2, n))) bad = 1;
    if (a >= 0 && (c != a || memcmp(d1, d3, n))) bad = 1;          /* a valid n-byte block decodes the same with capacity n */
    if (a < 0 && c == (long)n) bad = 1;                              /* capacity n accepts an n-byte block that exact rejects */
    *verdict = a;
    free(e); free(d1); free(d2); free(d3);
    return bad;
}

int main(int argc, char** argv) {
    long N, it, valid = 0, bad = 0;
    int nb, i;
    uint8_t** blk; size_t* bn; size_t* on;
    if (argc < 3) { fprintf(stderr, "usage: hc2fuzz N BLOCK...\n"); return 2; }
    N = atol(argv[1]); nb = argc - 2;
    blk = (uint8_t**)malloc(sizeof(*blk) * nb); bn = (size_t*)malloc(sizeof(*bn) * nb); on = (size_t*)malloc(sizeof(*on) * nb);
    for (i = 0; i < nb; i++) {
        int s;
        blk[i] = rf(argv[2 + i], &bn[i]);
        s = LZ6_getDecodedSize_hc2((const char*)blk[i], (int)bn[i]);
        if (s < 0) { fprintf(stderr, "%s: not an hc v2 block\n", argv[2 + i]); return 2; }
        on[i] = (size_t)s;
    }
    for (it = 0; it < N; it++) {
        const int k = (int)(rnd() % (uint64_t)nb);
        size_t n = bn[k], len = n, j, osz = on[k];
        uint8_t* b = (uint8_t*)malloc(n + 8);
        long v; int kind = (int)(rnd() % 7), s;
        memcpy(b, blk[k], n);
        if (kind == 0) { int c = 1 + (int)(rnd() % 8); while (c--) b[rnd() % n] ^= (uint8_t)(1u << (rnd() % 8)); }
        else if (kind == 1) len = (size_t)(rnd() % n);
        else if (kind == 2) { size_t p = (size_t)(rnd() % n), l = 1 + (size_t)(rnd() % 64); for (j = p; j < p + l && j < n; j++) b[j] = (uint8_t)rnd(); }
        else if (kind == 3) { size_t p = (size_t)(rnd() % (n < 24 ? n : 24)); b[p] ^= (uint8_t)(1 + rnd() % 255); }   /* type, osize, segment header */
        else if (kind == 4 && n > 1) { size_t p = (size_t)(rnd() % n); memmove(b + p, b + p + 1, n - p - 1); len = n - 1; }   /* byte removed */
        else if (kind == 5) { size_t p = (size_t)(rnd() % (n + 1)); memmove(b + p + 1, b + p, n - p); b[p] = (uint8_t)rnd(); len = n + 1; }   /* byte inserted */
        else {   /* a token byte or a side byte set to an extreme value (extension escape 255, offset 0, ...) */
            static const uint8_t X[] = { 0, 1, 15, 63, 64, 95, 96, 127, 128, 191, 192, 255 };
            b[rnd() % n] = X[rnd() % sizeof X];
        }
        if (check(b, len, osz, &v)) { bad++; if (bad <= 10) printf("FAIL mutant of %s (kind %d, iteration %ld): decoders disagree\n", argv[2 + k], kind, it); }
        if (v >= 0) valid++;
        s = LZ6_getDecodedSize_hc2((const char*)b, (int)len);   /* the size the mutant declares, when it is another one */
        if (s >= 0 && (size_t)s != osz && s <= (64 << 20) && check(b, len, (size_t)s, &v)) { bad++; if (bad <= 10) printf("FAIL mutant of %s (kind %d, iteration %ld), declared size %d: decoders disagree\n", argv[2 + k], kind, it, s); }
        free(b);
    }
    for (i = 0; i < nb; i++) free(blk[i]);
    free(blk); free(bn); free(on);
    printf("hc2fuzz: %ld mutants, %ld decoded, %ld disagreements\n", N, valid, bad);
    return bad != 0;
}
