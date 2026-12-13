/* bakeoff/hc2/test_dec.c: hc v2 test, from the development tree (v10/final/tests/test_dec.c), names of the lz6 port. */
/* test_dec.c (t_dec stage): round trip of inputs built to hit the decoder paths changed in stage 2: short offsets 1..15
 * (pattern copy), match lengths around 16/32/48 and 255+ (sd[-1] extension byte, 255 escapes), literal runs around
 * 16 and 255+ (long-literal path, rewind to the checked path near the end), at every level, exact-size heap buffers
 * (ASAN+UBSan). Also decodes every truncation and every single-byte corruption of a few blocks. Exit 0 = pass. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
static unsigned rs = 12345;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static size_t gen(unsigned char* b, size_t n, int mode) {
    size_t i = 0;
    while (i < n) {
        unsigned k = rnd() % 4, len;
        if (k == 0) { len = 1 + rnd() % (mode ? 300 : 20); while (len-- && i < n) b[i++] = (unsigned char)rnd(); }
        else {
            unsigned p = 1 + rnd() % (k == 1 ? 7 : k == 2 ? 15 : 64);
            static const unsigned L[] = { 3, 4, 15, 16, 17, 18, 19, 31, 32, 33, 47, 48, 49, 64, 260, 270, 600 };
            len = L[rnd() % 17];
            if (i < p) { b[i++] = (unsigned char)rnd(); continue; }
            while (len-- && i < n) { b[i] = b[i - p]; i++; }
        }
    }
    return n;
}
int main(void) {
    int fails = 0, cases = 0;
    LZ6HC2_cctx* c = LZ6HC2_cctx_create();
    static const size_t N[] = { 1, 15, 16, 17, 100, 127, 128, 129, 200, 1000, 4096, 65536, 300000 };
    for (int mode = 0; mode < 2; mode++) for (unsigned ni = 0; ni < sizeof N / sizeof N[0]; ni++) for (int lv = 1; lv <= 15; lv++) {
        size_t n = N[ni]; unsigned char* s = malloc(n); gen(s, n, mode);
        size_t cap = LZ6HC2_bound(n); unsigned char* cb = malloc(cap);
        size_t cn = LZ6HC2_compress_ctx(c, lv, s, n, cb, cap);
        unsigned char* x = malloc(cn); memcpy(x, cb, cn); unsigned char* y = malloc(n);
        long r = LZ6HC2_decompress(x, cn, y, n); cases++;
        if (!cn || r != (long)n || memcmp(y, s, n)) { fails++; printf("FAIL mode %d n %zu level %d (cn %zu r %ld)\n", mode, n, lv, cn, r); }
        if (n <= 4096 && lv % 4 == 1) {   /* truncations and corruptions: must not crash (ASAN) */
            for (size_t t = 0; t < cn; t++) { unsigned char* z = malloc(t ? t : 1); memcpy(z, cb, t); LZ6HC2_decompress(z, t, y, n); free(z); }
            for (size_t t = 0; t < cn; t++) for (int v = 0; v < 3; v++) {
                unsigned char* z = malloc(cn); memcpy(z, cb, cn); z[t] = v == 0 ? 0xFF : v == 1 ? 0 : (unsigned char)(z[t] ^ (1u << (rnd() & 7)));
                LZ6HC2_decompress(z, cn, y, n); free(z); }
        }
        free(s); free(cb); free(x); free(y);
    }
    LZ6HC2_cctx_free(c);
    printf("test_dec: %d cases, %d failures\n", cases, fails);
    return fails != 0;
}
