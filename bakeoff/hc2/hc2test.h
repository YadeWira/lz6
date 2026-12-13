/* hc2test.h: what the hc v2 tests (bakeoff/hc2) need beyond the library's internal interface. */
#ifndef HC2TEST_H
#define HC2TEST_H
#include "lz6hc2_internal.h"
/* one-shot compression with a temporary context (the development tree's hc2v_compress; lz6 keeps a context) */
static size_t LZ6HC2_compress_once(int level, const void* src, size_t n, void* dst, size_t cap) {
    LZ6HC2_cctx* c = LZ6HC2_cctx_create(); size_t r;
    if (!c) return 0;
    r = LZ6HC2_compress_ctx(c, level, src, n, dst, cap);
    LZ6HC2_cctx_free(c);
    return r;
}
#endif
