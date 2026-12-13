/* bakeoff/fuzz/fz_hc2_rt.c: libFuzzer target for hc v2 (from v10/final/tests/lf_rt.c), names of the lz6 port; built by build.sh. */
/* lf_rt.c: libFuzzer round-trip target for the hc2v encoders. Input: 2 parameter bytes + data. Byte 0 picks the
 * level (1 + b % 15); byte 1 picks the sub-block settings (b % 4: level default, sblog 10 with a high raw threshold,
 * sblog 0, sblog 12 + rawseq 24). The data is compressed with a reused context, decoded from an exact-size copy into
 * an exact-size buffer and compared. Build: bakeoff/fuzz/build.sh. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"
static LZ6HC2_cctx* C;
int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size < 2) return 0;
    if (!C) C = LZ6HC2_cctx_create();
    int level = 1 + data[0] % 15, sb = data[1] % 4;
    const uint8_t* s = data + 2; size_t n = size - 2;
    LZ6HC2_params p; LZ6HC2_level_params(level, &p);
    if (sb == 1) { p.sblog = 10; p.rawrel = 64; p.rawseq = 8; }
    else if (sb == 2) p.sblog = 0;
    else if (sb == 3) { p.sblog = 12; p.rawseq = 24; }
    size_t cap = LZ6HC2_bound(n); uint8_t* c = (uint8_t*)malloc(cap);
    size_t cn = LZ6HC2_compress_params(C, &p, s, n, c, cap);
    if (!cn) __builtin_trap();
    uint8_t* x = (uint8_t*)malloc(cn); memcpy(x, c, cn);
    uint8_t* y = (uint8_t*)malloc(n ? n : 1);
    long r = LZ6HC2_decompress(x, cn, y, n);
    if (r != (long)n || memcmp(y, s, n)) __builtin_trap();
    free(c); free(x); free(y);
    return 0;
}
