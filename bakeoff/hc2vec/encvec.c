/* encvec.c: the encoder vectors of bakeoff/hc2vec. Five synthetic inputs, generated here (no file needed), each
 * compressed by LZ6_compress_hc2 at levels 1-15 into one block.
 *   encvec OUTDIR          writes OUTDIR/e_INPUT.orig and OUTDIR/e_INPUT_LNN.hc2, prints one manifest line per block
 *   encvec -check VECDIR   compresses again and compares with VECDIR/e_INPUT_LNN.hc2: prints "name OK" or "name DIFF"
 *                          per block; exit 1 on any DIFF. The encoder's output must be the same on every platform
 *                          (verify.sh runs this on x86-64, i386 and aarch64). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "lz6hc2.h"
typedef unsigned char u8;
static uint32_t st;
static uint32_t rn(void) { st ^= st << 13; st ^= st >> 17; st ^= st << 5; return st; }

static size_t gen(int which, u8* p) {
    static const char* W[] = { "the ", "of ", "and ", "block ", "match ", "offset ", "literal ", "decoder ", "stream ", "a ",
                               "segment ", "length ", "is ", "to ", "in ", "token ", "side ", "with ", "rep0 ", "byte " };
    size_t n = 0, i, j;
    st = 0x1234567u + (uint32_t)which * 7919u;
    switch (which) {
    case 0:   /* text: words, sentences, a few long repeats */
        while (n < 65536) {
            if (n > 5000 && rn() % 64 == 0) { size_t o = 1000 + rn() % (n - 1000), l = 20 + rn() % 300; for (j = 0; j < l && n < 65536; j++, n++) p[n] = p[n - o]; continue; }
            { const char* w = W[rn() % 20]; for (j = 0; w[j] && n < 65536; j++) p[n++] = (u8)w[j]; }
            if (rn() % 12 == 0 && n < 65535) { p[n++] = '.'; p[n++] = '\n'; }
        }
        return 65536;
    case 1:   /* records: 24-byte structs with counters, flags and a slowly changing name */
        for (i = 0; n + 24 <= 65520; i++) {
            uint32_t a = (uint32_t)i * 3, b = 1000000 + (uint32_t)i * 17;
            p[n] = (u8)a; p[n + 1] = (u8)(a >> 8); p[n + 2] = (u8)(a >> 16); p[n + 3] = (u8)(a >> 24);
            p[n + 4] = (u8)b; p[n + 5] = (u8)(b >> 8); p[n + 6] = (u8)(b >> 16); p[n + 7] = (u8)(b >> 24);
            p[n + 8] = (u8)(rn() % 4); for (j = 9; j < 16; j++) p[n + j] = 0;
            for (j = 16; j < 24; j++) p[n + j] = (u8)("recordAB"[j - 16] + (i / 500) % 3);
            n += 24;
        }
        return n;
    case 2:   /* far: 256 KiB with repeats from up to 200 KiB back (o24 offsets) and short runs */
        for (n = 0; n < 4096; n++) p[n] = (u8)rn();
        while (n < 262144) {
            uint32_t r = rn() % 8; size_t l, o;
            if (r < 4) { o = 1 + rn() % (n < 200000 ? n : 200000); l = 8 + rn() % 200; for (j = 0; j < l && n < 262144; j++, n++) p[n] = p[n - o]; }
            else if (r < 6) { u8 c = (u8)rn(); l = 4 + rn() % 40; for (j = 0; j < l && n < 262144; j++) p[n++] = c; }
            else { l = 1 + rn() % 12; for (j = 0; j < l && n < 262144; j++) p[n++] = (u8)rn(); }
        }
        return n;
    case 3:   /* random: incompressible (a RAW block at every level) */
        for (n = 0; n < 20000; n++) p[n] = (u8)rn();
        return n;
    default:  /* mixed: 150 KiB random then text-like data (stored and LZ segments in one block at some levels) */
        for (n = 0; n < 153600; n++) p[n] = (u8)rn();
        while (n < 307200) { const char* w = W[rn() % 20]; for (j = 0; w[j] && n < 307200; j++) p[n++] = (u8)w[j]; }
        return n;
    }
}
static const char* NAME[5] = { "text", "records", "far", "random", "mixed" };

int main(int argc, char** argv) {
    int check = argc == 3 && !strcmp(argv[1], "-check"), w, l, bad = 0;
    const char* dir = argv[argc - 1];
    u8* src = (u8*)malloc(320000); char* dst = (char*)malloc(LZ6_compressBound_hc2(320000)); char* ref = (char*)malloc(400000);
    LZ6_hc2ctx_t* c = LZ6_createHC2();
    char fn[1024]; FILE* f;
    if (argc != 2 && !check) { fprintf(stderr, "usage: encvec OUTDIR | encvec -check VECDIR\n"); return 2; }
    if (!src || !dst || !ref || !c) return 2;
    for (w = 0; w < 5; w++) {
        size_t n = gen(w, src);
        if (!check) {
            snprintf(fn, sizeof fn, "%s/e_%s.orig", dir, NAME[w]); f = fopen(fn, "wb");
            if (!f || fwrite(src, 1, n, f) != n || fclose(f)) { perror(fn); return 2; }
        }
        for (l = 1; l <= 15; l++) {
            int cn = LZ6_compress_hc2(c, (const char*)src, dst, (int)n, LZ6_compressBound_hc2((int)n), l);
            if (cn <= 0) { printf("e_%s_L%02d FAIL compress\n", NAME[w], l); bad = 1; continue; }
            snprintf(fn, sizeof fn, "%s/e_%s_L%02d.hc2", dir, NAME[w], l);
            if (check) {
                size_t rl; f = fopen(fn, "rb"); if (!f) { perror(fn); return 2; }
                rl = fread(ref, 1, 400000, f); fclose(f);
                if (rl == (size_t)cn && !memcmp(ref, dst, rl)) printf("e_%s_L%02d OK\n", NAME[w], l);
                else { printf("e_%s_L%02d DIFF (%d bytes, stored %zu)\n", NAME[w], l, cn, rl); bad = 1; }
            } else {
                f = fopen(fn, "wb"); if (!f || fwrite(dst, 1, (size_t)cn, f) != (size_t)cn || fclose(f)) { perror(fn); return 2; }
                printf("e_%s_L%02d\tLZ6_compress_hc2 level %d of e_%s.orig (%zu bytes)\n", NAME[w], l, l, NAME[w], n);
            }
        }
    }
    LZ6_freeHC2(c); free(src); free(dst); free(ref);
    return bad;
}
