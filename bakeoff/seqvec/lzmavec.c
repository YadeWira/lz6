/* SPDX-License-Identifier: MIT */
/*
 * lzmavec.c - one adaptive-block test vector from an encoder that is not lz6's: liblzma (xz).
 *   lzmavec IN OFFSET LENGTH LC LP PB PRESET OUT.seq OUT.orig
 * Takes LENGTH bytes of IN from OFFSET, codes them with liblzma's raw LZMA1 encoder (LZMA_FILTER_LZMA1EXT, no end
 * marker, dictionary = the input) at PRESET with the given lc / lp / pb, wraps the stream as an lz6 adaptive block
 * ([0x60][isize:4][props][stream]), checks that LZ6_decompress_seq decodes it and writes the block and the original.
 * liblzma writes what lz6 does not (short reps, 2-byte matches, the reps' initial distance 1), so these vectors test
 * the decoder against the LZMA coder itself. The bytes depend on the version of liblzma (made with 5.8).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <lzma.h>
#include "lz6seq.h"

static int put(const char* name, const void* d, size_t n)
{
    FILE* f = fopen(name, "wb");
    if (!f || fwrite(d, 1, n, f) != n || fclose(f)) { perror(name); return 0; }
    return 1;
}
int main(int argc, char** argv)
{
    if (argc != 10) { fprintf(stderr, "usage: lzmavec IN OFFSET LENGTH LC LP PB PRESET OUT.seq OUT.orig\n"); return 2; }
    const long off = strtol(argv[2], NULL, 0), len = strtol(argv[3], NULL, 0);
    const int lc = atoi(argv[4]), lp = atoi(argv[5]), pb = atoi(argv[6]), preset = atoi(argv[7]);
    if (len <= 0 || lc < 0 || lp < 0 || pb < 0 || lc + lp > 4 || pb > 4) { fprintf(stderr, "bad arguments\n"); return 2; }
    unsigned char* s = (unsigned char*)malloc((size_t)len);
    FILE* f = fopen(argv[1], "rb");
    if (!s || !f || fseek(f, off, SEEK_SET) || fread(s, 1, (size_t)len, f) != (size_t)len) { fprintf(stderr, "%s: read error\n", argv[1]); return 2; }
    fclose(f);
    lzma_options_lzma o;
    if (lzma_lzma_preset(&o, (uint32_t)preset)) { fprintf(stderr, "bad preset\n"); return 2; }
    o.lc = (uint32_t)lc; o.lp = (uint32_t)lp; o.pb = (uint32_t)pb; o.ext_flags = 0;
    o.dict_size = len < 4096 ? 4096 : (uint32_t)len;
    lzma_filter fl[2] = { { LZMA_FILTER_LZMA1EXT, &o }, { LZMA_VLI_UNKNOWN, NULL } };
    const size_t cap = (size_t)len + (size_t)len / 2 + 1024;
    unsigned char* blk = (unsigned char*)malloc(cap + 6);
    size_t op = 0;
    if (!blk || lzma_raw_buffer_encode(fl, NULL, s, (size_t)len, blk + 6, &op, cap) != LZMA_OK) { fprintf(stderr, "liblzma failed\n"); return 1; }
    blk[0] = 0x60;
    blk[1] = (unsigned char)len; blk[2] = (unsigned char)(len >> 8); blk[3] = (unsigned char)(len >> 16); blk[4] = (unsigned char)(len >> 24);
    blk[5] = (unsigned char)(0x80 + lc + 5 * lp + 25 * pb);
    char* out = (char*)malloc((size_t)len + 64);
    if (!out || LZ6_decompress_seq((char*)blk, op + 6, out, (size_t)len) != (size_t)len || memcmp(out, s, (size_t)len)) {
        fprintf(stderr, "%s: LZ6_decompress_seq does not decode it\n", argv[8]); return 1;
    }
    return !(put(argv[8], blk, op + 6) && put(argv[9], s, (size_t)len));
}
