/* bakeoff/hc2/hc2frame.c: frame-level tests of hc v2 (FLG bit 1, block header bit 29), from the frame patch's test
 * (v9/fix/test/ftest.c), built against the library (hc2gate.sh: ASAN+UBSan, 64-bit and -m32). */
/* ftest.c : frame-level tests of hc v2 in the lz6 frame (lib/lz6frame.c),
 * against the library.
 *   ftest rt FILE...      round trips: hc2 frames (levels 1-15, several block sizes) decoded by the streaming
 *                         decoder (whole buffer and 4 KB output chunks) and block by block with
 *                         LZ6F_decompressBlockIndependent; checks FLG bit 1, block header bits; also lz and seq
 *                         frames (FLG bit 1 clear). Prints one checksum line per (file, level, bsid) of the frame.
 *   ftest neg             crafted frame errors (FLG bit 0, bit 1 + BD 6/7, bit 29 without FLG bit 1, bits 29+30,
 *                         truncated / corrupted hc2 payloads, a block decoding larger than the frame block size).
 *   ftest mk LEVEL BSID IN OUT    writes one hc2 frame (for the CLI and old-decoder tests).
 * Exit 0 = all pass. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lz6frame.h"
#include "lz6hc2.h"
#include "xxhash.h"

static int fails, runs;
#define CHECK(c, ...) do { runs++; if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static unsigned char* rf(const char* p, size_t* n) {
    FILE* f = fopen(p, "rb"); if (!f) { perror(p); exit(2); }
    fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* b = malloc(s ? (size_t)s : 1); if (s && fread(b, 1, (size_t)s, f) != (size_t)s) exit(2); fclose(f); *n = (size_t)s; return b;
}
static unsigned rd32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
static void wr32(unsigned char* p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }

static size_t mkframe(const void* src, size_t n, int level, int bsid, int codec, int csum, unsigned char** out) {
    LZ6F_preferences_t p; memset(&p, 0, sizeof p);
    p.compressionLevel = level; p.frameInfo.blockSizeID = (LZ6F_blockSizeID_t)bsid; p.frameInfo.blockCodec = (LZ6F_blockCodec_t)codec;
    p.frameInfo.contentChecksumFlag = csum ? LZ6F_contentChecksumEnabled : LZ6F_noContentChecksum;
    p.frameInfo.blockMode = LZ6F_blockIndependent;
    size_t cap = LZ6F_compressFrameBound(n, &p); *out = malloc(cap);
    size_t r = LZ6F_compressFrame(*out, cap, src, n, &p);
    if (LZ6F_isError(r)) { printf("compressFrame: %s\n", LZ6F_getErrorName(r)); return 0; }
    return r;
}
/* streaming decode with output chunks of oc bytes (0 = whole buffer); returns decoded size or (size_t)-1 */
static size_t sdec(const unsigned char* f, size_t fn, unsigned char* dst, size_t cap, size_t oc, const char** err) {
    LZ6F_decompressionContext_t d; LZ6F_createDecompressionContext(&d, LZ6F_VERSION);
    size_t ip = 0, op = 0; *err = "";
    for (;;) {
        size_t isz = fn - ip, osz = cap - op; if (oc && osz > oc) osz = oc;
        size_t r = LZ6F_decompress(d, dst + op, &osz, f + ip, &isz, NULL);
        if (LZ6F_isError(r)) { *err = LZ6F_getErrorName(r); LZ6F_freeDecompressionContext(d); return (size_t)-1; }
        ip += isz; op += osz;
        if (r == 0) break;
        if (isz == 0 && osz == 0) { *err = "stalled"; LZ6F_freeDecompressionContext(d); return (size_t)-1; }
    }
    LZ6F_freeDecompressionContext(d);
    return op;
}
/* block by block with LZ6F_decompressBlockIndependent; checks the header bits; returns decoded size or -1 */
static size_t bdec(const unsigned char* f, size_t fn, unsigned char* dst, size_t cap, int expectHC2, int* nhc2) {
    unsigned char flg = f[4], bd = f[5]; size_t ip = 4 + 2 + ((flg >> 3) & 1) * 8 + 1, op = 0;
    static const size_t bs[8] = { 0, 64 << 10, 256 << 10, 1 << 20, 4 << 20, 16 << 20, 64 << 20, 256 << 20 };
    size_t mbs = bs[(bd >> 4) & 7]; unsigned char* blk = malloc(mbs); *nhc2 = 0;
    CHECK(((flg >> 1) & 1) == expectHC2, "FLG bit 1 = %d, expected %d", (flg >> 1) & 1, expectHC2);
    for (;;) {
        unsigned bh = rd32(f + ip); ip += 4; if (!bh) break;
        size_t cs = (bh & 0x80000000u) ? (bh & 0x7FFFFFFFu) : (bh & 0x20000000u) ? (bh & 0x1FFFFFFFu) : (bh & 0x3FFFFFFFu);
        if (expectHC2) CHECK((bh & 0x80000000u) || ((bh & 0x20000000u) && !(bh & 0x40000000u)), "hc2 frame block header %08x", bh);
        else CHECK(!(bh & 0x20000000u) || (bh & 0x80000000u), "non-hc2 frame with bit 29: %08x", bh);
        *nhc2 += !(bh & 0x80000000u) && (bh & 0x20000000u);
        size_t r = LZ6F_decompressBlockIndependent(blk, mbs, f + ip, bh); ip += cs;
        if (LZ6F_isError(r) || op + r > cap) { free(blk); return (size_t)-1; }
        memcpy(dst + op, blk, r); op += r;
    }
    free(blk); return op;
}

static int rt(int argc, char** argv) {
    static const int lv[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    for (int a = 0; a < argc; a++) {
        size_t n; unsigned char* s = rf(argv[a], &n); unsigned char* y = malloc(n + 1);
        const char* nm = strrchr(argv[a], '/') ? strrchr(argv[a], '/') + 1 : argv[a];
        for (int li = 0; li < 15; li++) {
            int bsids[3] = { 4, 5, 7 }; int nb = (lv[li] == 1 || lv[li] == 9 || lv[li] == 15) ? 3 : 1;   /* bsid 7 -> lowered to 5 */
            for (int bi = 0; bi < nb; bi++) {
                int bsid = nb == 1 ? 5 : bsids[bi];
                unsigned char* f; size_t fn = mkframe(s, n, lv[li], bsid, 2, 1, &f); const char* err; int nh;
                CHECK(fn > 0, "%s L%d B%d compress", nm, lv[li], bsid);
                if (!fn) continue;
                CHECK(((f[5] >> 4) & 7) <= 5, "%s L%d B%d: BD %d > 5", nm, lv[li], bsid, (f[5] >> 4) & 7);
                size_t r1 = sdec(f, fn, y, n + 1, 0, &err);
                CHECK(r1 == n && !memcmp(s, y, n), "%s L%d B%d stream decode (%s)", nm, lv[li], bsid, err);
                memset(y, 0, n);
                size_t r2 = sdec(f, fn, y, n + 1, 4096, &err);
                CHECK(r2 == n && !memcmp(s, y, n), "%s L%d B%d stream decode 4K chunks (%s)", nm, lv[li], bsid, err);
                memset(y, 0, n);
                size_t r3 = bdec(f, fn, y, n + 1, 1, &nh);
                CHECK(r3 == n && !memcmp(s, y, n), "%s L%d B%d block decode", nm, lv[li], bsid);
                printf("%s L%d B%d %zu -> %zu hc2blocks %d xxh %08x\n", nm, lv[li], bsid, n, fn, nh, XXH32(f, fn, 0));
                free(f);
            }
        }
        /* lz (hc v1) and seq frames through the patched library: FLG bit 1 clear, no bit 29, still decode */
        int ol[4][2] = { { 0, 0 }, { 9, 0 }, { 1, 1 }, { 9, 1 } };
        for (int k = 0; k < 4; k++) {
            unsigned char* f; size_t fn = mkframe(s, n, ol[k][0], 4, ol[k][1], 1, &f); const char* err; int nh;
            size_t r1 = sdec(f, fn, y, n + 1, 0, &err);
            CHECK(fn && r1 == n && !memcmp(s, y, n), "%s %s L%d stream decode (%s)", nm, ol[k][1] ? "seq" : "lz", ol[k][0], err);
            size_t r3 = bdec(f, fn, y, n + 1, 0, &nh);
            CHECK(r3 == n && !memcmp(s, y, n) && nh == 0, "%s %s L%d block decode", nm, ol[k][1] ? "seq" : "lz", ol[k][0]);
            printf("%s %s L%d %zu -> %zu xxh %08x\n", nm, ol[k][1] ? "seq" : "lz", ol[k][0], n, fn, XXH32(f, fn, 0));
            free(f);
        }
        free(s); free(y);
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}

/* header checksum: second byte of xxh32 of the descriptor */
static void fixhc(unsigned char* f) { size_t hl = 2 + ((f[4] >> 3) & 1) * 8; f[4 + hl] = (unsigned char)(XXH32(f + 4, hl, 0) >> 8); }

static int neg(void) {
    size_t n = 300000; unsigned char* s = malloc(n); unsigned char* y = malloc(16 << 20);
    for (size_t i = 0; i < n; i++) s[i] = (unsigned char)("hc v2 frame test "[i % 17] + (i / 1000) % 3);
    unsigned char* f; size_t fn = mkframe(s, n, 6, 4, 2, 0, &f); const char* err; size_t r;
    unsigned char* g = malloc(fn);
    size_t bh0 = 4 + 2 + 1;   /* no content size */
    CHECK(fn && (f[4] & 2) && (rd32(f + bh0) & 0x20000000u), "base frame is hc2 with a bit-29 block");
    r = sdec(f, fn, y, n, 0, &err); CHECK(r == n && !memcmp(s, y, n), "base frame decodes (%s)", err);
#define MUT(name, code, want) do { memcpy(g, f, fn); { code; } r = sdec(g, fn, y, n, 0, &err); \
        CHECK(r == (size_t)-1 && strstr(err, want), "%s: got %zd '%s', want error %s", name, (ssize_t)r, err, want); \
        printf("neg %-44s -> %s\n", name, err); } while (0)
    MUT("FLG bit 0 (reserved)", { g[4] |= 1; fixhc(g); }, "reservedFlag_set");
    MUT("FLG bit 1 with BD 6 (64 MB blocks)", { g[5] = (unsigned char)(6 << 4); fixhc(g); }, "maxBlockSize_invalid");
    MUT("FLG bit 1 with BD 7 (256 MB blocks)", { g[5] = (unsigned char)(7 << 4); fixhc(g); }, "maxBlockSize_invalid");
    MUT("FLG bit 1 with linked blocks", { g[4] &= (unsigned char)~0x20; fixhc(g); }, "maxBlockSize_invalid");
    MUT("bit-29 block without FLG bit 1", { g[4] &= (unsigned char)~2; fixhc(g); }, "ERROR_GENERIC");
    MUT("bits 29 and 30 set", { wr32(g + bh0, rd32(g + bh0) | 0x40000000u); }, "ERROR_GENERIC");
    MUT("bit-29 block, payload byte 0 = 7 (bad type)", { g[bh0 + 4] = 7; }, "");
    MUT("bit-29 block, osize + 1", { g[bh0 + 5] ^= 1; }, "");
    MUT("bit-29 block, last payload byte dropped", { unsigned h = rd32(g + bh0); wr32(g + bh0, h - 1); }, "");
    /* a valid hc2 block that decodes to more than the frame's block size: 300000 bytes in a BD 1 (64 KB) frame */
    {
        unsigned char* f2; size_t fn2 = mkframe(s, n, 6, 4, 2, 0, &f2);
        memcpy(g, f2, fn2); g[5] = (unsigned char)(1 << 4); fixhc(g);
        unsigned h = rd32(g + bh0);
        if ((h & 0x1FFFFFFFu) > (64u << 10)) printf("neg (block 1 compressed > 64 KB: skipped osize > block size)\n");
        else { r = sdec(g, fn2, y, n, 0, &err); CHECK(r == (size_t)-1, "osize > frame block size: got %zd", (ssize_t)r); printf("neg %-44s -> %s\n", "osize 300000 > frame block size 64 KB", err); }
        /* per-block API with a small capacity */
        r = LZ6F_decompressBlockIndependent(y, 1000, f2 + bh0 + 4, h);
        CHECK(LZ6F_isError(r), "blockIndependent capacity 1000 < osize"); printf("neg %-44s -> %s\n", "blockIndependent cap 1000 < osize", LZ6F_isError(r) ? LZ6F_getErrorName(r) : "accepted");
        r = LZ6F_decompressBlockIndependent(y, 16 << 20, f2 + bh0 + 4, h | 0x40000000u);
        CHECK(LZ6F_isError(r), "blockIndependent bits 29+30"); printf("neg %-44s -> %s\n", "blockIndependent bits 29+30", LZ6F_isError(r) ? LZ6F_getErrorName(r) : "accepted");
        free(f2);
    }
    /* compressBegin with BD 7 and hc2 writes BD 5; a 16 MB + 1 input becomes two hc2 blocks */
    {
        size_t m = (16u << 20) + 1; unsigned char* b = malloc(m); for (size_t i = 0; i < m; i++) b[i] = (unsigned char)(i * 2654435761u >> 24) & 0x3F;
        unsigned char* f3; size_t fn3 = mkframe(b, m, 1, 7, 2, 1, &f3); unsigned char* z = malloc(m); int nh;
        CHECK(fn3 && ((f3[5] >> 4) & 7) == 5, "BD 7 lowered to 5 for hc2");
        r = bdec(f3, fn3, z, m, 1, &nh);
        CHECK(r == m && !memcmp(b, z, m) && nh == 1, "16 MB + 1 -> 1 hc2 block + the 1-byte tail stored (got %d, r %zd)", nh, (ssize_t)r);
        printf("neg %-44s -> %d hc2 blocks, BD %d\n", "16 MB + 1 bytes, BD 7 requested", nh, (f3[5] >> 4) & 7);
        free(b); free(f3); free(z);
    }
    free(s); free(y); free(f); free(g);
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}

int main(int argc, char** argv) {
    if (argc >= 2 && !strcmp(argv[1], "rt")) return rt(argc - 2, argv + 2);
    if (argc >= 2 && !strcmp(argv[1], "neg")) return neg();
    if (argc == 6 && !strcmp(argv[1], "mk")) {
        size_t n; unsigned char* s = rf(argv[4], &n); unsigned char* f;
        size_t fn = mkframe(s, n, atoi(argv[2]), atoi(argv[3]), 2, 1, &f);
        FILE* o = fopen(argv[5], "wb"); if (!o || fwrite(f, 1, fn, o) != fn) return 2; fclose(o); return 0;
    }
    fprintf(stderr, "usage: ftest rt FILE... | ftest neg | ftest mk LEVEL BSID IN OUT\n"); return 2;
}
