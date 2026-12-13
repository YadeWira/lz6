/* bakeoff/hc2/capt.c: hc v2 test, from the development tree (v9/judge/craft/capt.c), names of the lz6 port. */
/* capt.c (judge, v9): LZ6HC2_decoded_size / LZ6HC2_decompress_cap / the n <= 2^24 limit (A1 fix), exact-size buffers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
static int fails;
#define T(c, msg) do { if (!(c)) { printf("FAIL %s\n", msg); fails++; } else printf("ok   %s\n", msg); } while (0)
static unsigned char* dup(const unsigned char* p, size_t n) { unsigned char* q = malloc(n ? n : 1); memcpy(q, p, n); return q; }
int main(void) {
    const size_t M = (size_t)1 << 24;
    unsigned char* big = calloc(M + 2, 1); unsigned char* out = malloc(M + 1);
    /* RAW blocks of 2^24 and 2^24 + 1 bytes */
    unsigned char* r1 = malloc(M + 2); r1[0] = 0; memset(r1 + 1, 7, M + 1);
    T(LZ6HC2_decoded_size(r1, M + 1) == (long)M, "RAW 2^24: decoded_size = 2^24");
    T(LZ6HC2_decompress(r1, M + 1, out, M) == (long)M, "RAW 2^24 decodes");
    T(LZ6HC2_decoded_size(r1, M + 2) == -1, "RAW 2^24+1: decoded_size rejects");
    T(LZ6HC2_decompress(r1, M + 2, out, M + 1) == -1, "RAW 2^24+1: decompress rejects");
    T(LZ6HC2_decompress_cap(r1, M + 1, out, M - 1) == -1, "RAW 2^24, cap 2^24-1: rejected");
    T(LZ6HC2_decompress_cap(r1, M + 1, out, M) == (long)M, "RAW 2^24, cap 2^24: ok");
    /* LZ: compress 2^24 zeros at L1 and L15, then patch osize */
    LZ6HC2_cctx* c = LZ6HC2_cctx_create(); size_t cap = LZ6HC2_bound(M); unsigned char* d = malloc(cap);
    for (int L = 1; L <= 15; L += 14) {
        size_t z = LZ6HC2_compress_ctx(c, L, big, M, d, cap); unsigned char* b = dup(d, z);
        T(z && LZ6HC2_decoded_size(b, z) == (long)M, "LZ 2^24 zeros: decoded_size");
        T(LZ6HC2_decompress_cap(b, z, out, M) == (long)M, "LZ 2^24 zeros: cap exact");
        T(LZ6HC2_decompress_cap(b, z, out, M - 1) == -1, "LZ 2^24 zeros: cap - 1 rejected");
        T(LZ6HC2_decompress(b, z, out, M - 1) == -1, "LZ 2^24 zeros: n mismatch rejected");
        free(b);
    }
    /* LZ header with osize 2^24 + 1 (varint), no body; osize 2^32-1; 5-byte varint with high bits */
    { unsigned char h[] = { 1, 0x81, 0x80, 0x80, 0x08 }; unsigned char* b = dup(h, sizeof h);
      T(LZ6HC2_decoded_size(b, sizeof h) == -1, "LZ osize 2^24+1: decoded_size rejects");
      T(LZ6HC2_decompress(b, sizeof h, big, M + 1) == -1, "LZ osize 2^24+1: decompress rejects"); free(b); }
    { unsigned char h[] = { 1, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F }; unsigned char* b = dup(h, sizeof h);
      T(LZ6HC2_decoded_size(b, sizeof h) == -1, "LZ osize 2^32-1: rejected"); free(b); }
    { unsigned char h[] = { 1, 0x80, 0x80, 0x80, 0x80, 0x10 }; unsigned char* b = dup(h, sizeof h);
      T(LZ6HC2_decoded_size(b, sizeof h) == -1, "LZ 5-byte varint bit 32: rejected"); free(b); }
    { unsigned char h[] = { 1 }; unsigned char* b = dup(h, 1); T(LZ6HC2_decoded_size(b, 1) == -1, "LZ truncated osize"); free(b); }
    { unsigned char h[] = { 2, 0 }; unsigned char* b = dup(h, 2); T(LZ6HC2_decoded_size(b, 2) == -1, "type 2 rejected"); free(b); }
    { unsigned char h[] = { 1, 0 }; unsigned char* b = dup(h, 2); T(LZ6HC2_decompress_cap(b, 2, out, 0) == 0, "LZ empty block: 0"); free(b); }
    { unsigned char h[] = { 0 }; unsigned char* b = dup(h, 1); T(LZ6HC2_decompress_cap(b, 1, out, 0) == 0, "RAW empty block: 0"); free(b); }
    T(LZ6HC2_decoded_size(big, 0) == -1, "cn 0 rejected");
    printf("capt: %d failures\n", fails); return fails != 0; }
