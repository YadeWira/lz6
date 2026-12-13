/* bakeoff/hc2/test_poc.c: hc v2 test, from the development tree (v10/final/tests/test_poc.c), names of the lz6 port. */
/* test_poc.c: decoder regression tests (crafted blocks) and a small encoder round trip. Build under ASAN+UBSan, 64-bit
 * and -m32 (build.sh tests). Every crafted block is decoded from an exact-size heap copy into an exact-size heap
 * output, so the sanitizers see any access outside them. Exit 0 = all pass. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hc2test.h"

typedef unsigned char u8;
static int fails, runs;

/* ---------- block builder ---------- */
typedef struct { u8* b; size_t n, cap; } buf;
static void bput(buf* b, u8 v) { if (b->n == b->cap) { b->cap = b->cap ? 2 * b->cap : 256; b->b = realloc(b->b, b->cap); } b->b[b->n++] = v; }
static void bvar(buf* b, unsigned long v) { while (v >= 128) { bput(b, (u8)(v | 128)); v >>= 7; } bput(b, (u8)v); }
static void bmem(buf* b, const u8* p, size_t n) { for (size_t i = 0; i < n; i++) bput(b, p[i]); }
static void bfill(buf* b, u8 v, size_t n) { for (size_t i = 0; i < n; i++) bput(b, v); }
/* LZ segment header */
static void blz(buf* b, size_t len, size_t nt, size_t ns, size_t nl) { bvar(b, len << 1); bvar(b, nt); bvar(b, ns); bvar(b, nl); }

/* decode from exact-size copies; returns the decoder's result, *out (if given) gets a malloc'ed copy of the output */
static long dec(const buf* b, size_t n, u8** out) {
    static int nd; const char* dd = getenv("POC_DUMP");   /* POC_DUMP=dir: also write each crafted block as a fuzzer seed */
    if (dd) { char nm[4096]; snprintf(nm, sizeof nm, "%s/poc_%03d", dd, nd++); FILE* f = fopen(nm, "wb");
        if (f) { u8 fl = 0; fwrite(&fl, 1, 1, f); if (b->n) fwrite(b->b, 1, b->n, f); fclose(f); } }
    u8* x = malloc(b->n ? b->n : 1); if (b->n) memcpy(x, b->b, b->n);
    u8* y = malloc(n ? n : 1);
    long r = LZ6HC2_decompress(x, b->n, y, n);
    free(x);
    if (out) *out = y; else free(y);
    return r;
}
static void expect(const char* name, long got, long want) {
    runs++;
    if (got != want) { fails++; printf("FAIL %-40s got %ld want %ld\n", name, got, want); }
    else printf("ok   %-40s %ld\n", name, got);
}

/* JUDGE.md bug 1 (v7 craft/c_s2.c): slen = 0, o8 tokens read their offset byte from the literal stream in the fast
 * loop (sd runs past sdend), then the checked loop computed (sdend - sd) < osz with sd > sdend: it wrapped, and the
 * offset bytes were read past the block. Must be rejected without any read outside the block. */
static void t_poc_s2(void) {
    enum { L = 2000, NS = 2100 };
    size_t n = 16 + 3 * (size_t)(NS - 4) + (L - 4);
    buf b = { 0 }; bput(&b, 1); bvar(&b, n); blz(&b, n, NS, 0, L);
    bfill(&b, 0, 4);          /* rep0, ll 1, ml 3, off 1 */
    bfill(&b, 96, NS - 4);    /* o8, ll 0, ml 3 */
    bfill(&b, 16, L);
    expect("poc c_s2 (fast loop exit, sd > sdend)", dec(&b, n, 0), -1);
    free(b.b);
}

/* Same condition through the other entry to the checked code: inside a fast batch (sd already in the literal stream)
 * a long literal run that does not fit the fast limits jumps to the checked sequence (safe_one) with sd > sdend. That
 * path was already rejected before the fix (its literal-length extension read checks sd >= sdend), so this is a
 * regression test of the rejection, not an over-read PoC. */
static void t_poc_s2_safe_one(void) {
    enum { L = 260, K1 = 5, K2 = 300 };
    /* token 15: rep0 ll 1, ml extended (side byte 254): ml = 18 + 254 = 272, off 1 */
    size_t n = 1 + 272 + 3 * K1 + (253 + 3) + 3 * K2 + (L - 1 - 253);
    buf b = { 0 }; bput(&b, 1); bvar(&b, n); blz(&b, n, 1 + K1 + 1 + K2, 1, L);
    bput(&b, 15); bfill(&b, 96, K1); bput(&b, 96 + 3 * 8); bfill(&b, 96, K2);
    bput(&b, 254);            /* side: the ml extension of the first token */
    bfill(&b, 250, L);        /* literals: also read as offsets (250) and as the ll extension (ll = 253) */
    expect("poc safe_one entry with sd > sdend", dec(&b, n, 0), -1);
    free(b.b);
}

/* a valid block that the fast loop decodes, as a control for the two PoCs above */
static void t_valid_fast(void) {
    enum { L = 400, NS = 600 };
    /* 4 x (rep0 ll1 ml3 off1), then o8 off 16 ll 0 ml 3 (side byte 16) x (NS - 4); literals all 'a' */
    size_t n = 16 + 3 * (size_t)(NS - 4) + (L - 4);
    buf b = { 0 }; bput(&b, 1); bvar(&b, n); blz(&b, n, NS, NS - 4, L);
    bfill(&b, 0, 4); bfill(&b, 96, NS - 4); bfill(&b, 16, NS - 4); bfill(&b, 'a', L);
    u8* o; long r = dec(&b, n, &o);
    size_t i; int same = 1; for (i = 0; i < n; i++) if (o[i] != 'a') same = 0;
    expect("valid fast-loop block", r == (long)n && same ? 0 : -1, 0);
    free(o); free(b.b);
}

/* ---------- segment layer ---------- */
static void t_segments(void) {
    buf b; long r; u8* o;
    /* raw "abcde", LZ: o8 off 5 ml 10 (sets rep0 = 5), raw "XYZ", LZ: rep0 ll 1 ml 3 + 2 trailing literals */
    {
        memset(&b, 0, sizeof b);
        size_t n = 5 + 9 + 3 + (1 + 3 + 2);
        bput(&b, 1); bvar(&b, n);
        bvar(&b, 5 << 1 | 1); bmem(&b, (const u8*)"abcde", 5);
        blz(&b, 9, 1, 1, 0); bput(&b, 96 + 6); bput(&b, 5);           /* o8 ll 0, ml 3 + 6 = 9 */
        bvar(&b, 3 << 1 | 1); bmem(&b, (const u8*)"XYZ", 3);
        blz(&b, 6, 1, 0, 3); bput(&b, 0); bmem(&b, (const u8*)"!?.", 3);  /* rep0 ll 1 ml 3 off 5; trailing 2 */
        r = dec(&b, n, &o);
        const char* want = "abcdeabcdeabcdXYZ!dXY?.";
        expect("segments: raw/LZ/raw/LZ, reps carry over", r == (long)n && !memcmp(o, want, n) ? 0 : -1, 0);
        if (r == (long)n && memcmp(o, want, n)) printf("     got %.*s\n", (int)n, o);
        free(o); free(b.b);
    }
    /* rep1 at the block start: off 1 > pos 0 */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 3); blz(&b, 3, 1, 0, 0); bput(&b, 64); expect("rep1 off 1 at pos 0", dec(&b, 3, 0), -1); free(b.b); }
    /* off 0 */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 4); blz(&b, 4, 1, 1, 1); bput(&b, 96 + 8); bput(&b, 0); bput(&b, 'q'); expect("o8 off 0", dec(&b, 4, 0), -1); free(b.b); }
    /* osize != n */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 5); expect("osize != n", dec(&b, 6, 0), -1); expect("osize == n", dec(&b, 5, 0), 5); free(b.b); }
    /* raw segment longer than n */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); bvar(&b, 6 << 1 | 1); bfill(&b, 1, 6); expect("raw segment > n", dec(&b, 5, 0), -1); free(b.b); }
    /* raw segment longer than the input */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 4); expect("raw segment > input", dec(&b, 5, 0), -1); free(b.b); }
    /* zero-length segment */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); bvar(&b, 0 << 1 | 1); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 5); expect("zero-length segment", dec(&b, 5, 0), -1); free(b.b); }
    /* trailing junk */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 6); expect("trailing byte", dec(&b, 5, 0), -1); free(b.b); }
    /* segments do not cover n */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 8); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 5); expect("segments short of n", dec(&b, 8, 0), -1); free(b.b); }
    /* LZ segment streams past the input */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); blz(&b, 5, 0, 0, 6); bfill(&b, 1, 5); expect("LZ streams > input", dec(&b, 5, 0), -1); free(b.b); }
    /* LZ segment whose trailing literals do not fill it */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); blz(&b, 5, 0, 0, 4); bfill(&b, 1, 4); expect("LZ literals short of len", dec(&b, 5, 0), -1); free(b.b); }
    /* LZ segment: unused side bytes */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 5); blz(&b, 5, 0, 1, 5); bfill(&b, 1, 6); expect("LZ unused side byte", dec(&b, 5, 0), -1); free(b.b); }
    /* varints: 5-byte with bits above 2^32, 6 bytes, truncated */
    { memset(&b, 0, sizeof b); bput(&b, 1); bmem(&b, (const u8*)"\x85\x80\x80\x80\x10", 5); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 5); expect("varint >= 2^32", dec(&b, 5, 0), -1); free(b.b); }
    { memset(&b, 0, sizeof b); bput(&b, 1); bmem(&b, (const u8*)"\x85\x80\x80\x80\x80\x00", 6); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 5); expect("varint 6 bytes", dec(&b, 5, 0), -1); free(b.b); }
    { memset(&b, 0, sizeof b); bput(&b, 1); bput(&b, 0x85); expect("varint truncated", dec(&b, 5, 0), -1); free(b.b); }
    { memset(&b, 0, sizeof b); bput(&b, 1); bmem(&b, (const u8*)"\x85\x80\x80\x80\x00", 5); bvar(&b, 5 << 1 | 1); bfill(&b, 1, 5); expect("varint 5 bytes, in range (valid)", dec(&b, 5, 0), 5); free(b.b); }
    /* block types */
    { memset(&b, 0, sizeof b); bput(&b, 2); bvar(&b, 1); expect("block type 2", dec(&b, 1, 0), -1); free(b.b); }
    { memset(&b, 0, sizeof b); bput(&b, 0); bfill(&b, 7, 4); expect("RAW cn != n + 1", dec(&b, 5, 0), -1); expect("RAW", dec(&b, 4, 0), 4); free(b.b); }
    { memset(&b, 0, sizeof b); expect("empty input", dec(&b, 0, 0), -1); }
    { memset(&b, 0, sizeof b); bput(&b, 0); expect("RAW n = 0", dec(&b, 0, 0), 0); free(b.b); }
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 0); expect("LZ n = 0, no segments", dec(&b, 0, 0), 0); free(b.b); }
    /* huge extensions: ml = 18 + 255 + 0xFFFFFF must not pass the segment end */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 300); blz(&b, 300, 1, 4, 1); bput(&b, 15); bmem(&b, (const u8*)"\xff\xff\xff\xff", 4); bput(&b, 'x'); expect("ml extension 2^24", dec(&b, 300, 0), -1); free(b.b); }
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 300); blz(&b, 300, 1, 5, 1); bput(&b, 96 + 24); bmem(&b, (const u8*)"\x01\xff\xff\xff\xff", 5); bput(&b, 'x'); expect("ll extension 2^24", dec(&b, 300, 0), -1); free(b.b); }
    /* side stream ends inside an extension */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 300); blz(&b, 300, 1, 2, 1); bput(&b, 15); bmem(&b, (const u8*)"\xff\x01", 2); bput(&b, 'x'); expect("truncated extension", dec(&b, 300, 0), -1); free(b.b); }
    /* LZ segment ending inside the next segment's range must be rejected: a match longer than its segment */
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 10); blz(&b, 5, 1, 0, 1); bput(&b, 1); bput(&b, 'a'); bvar(&b, 5 << 1 | 1); bfill(&b, 2, 5);
      /* token 1: rep0 ll 1 ml 4 = 5 bytes: fits; control */ expect("match fills its segment (valid)", dec(&b, 10, 0), 10); free(b.b); }
    { memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 10); blz(&b, 5, 1, 0, 1); bput(&b, 2); bput(&b, 'a'); bvar(&b, 4 << 1 | 1); bfill(&b, 2, 4);
      expect("match crosses its segment end", dec(&b, 10, 0), -1); free(b.b); }
}

/* ---------- encoder round trip (small and mixed inputs, sub-block settings that store many segments) ---------- */
static unsigned long long rs = 1;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)rs; }
static void gen(u8* p, size_t n, int kind) {
    size_t i = 0;
    while (i < n) {
        int m = kind >= 0 ? kind : (int)(rnd() % 4);
        size_t run = 1 + rnd() % 3000; if (run > n - i) run = n - i;
        if (m == 0) for (size_t j = 0; j < run; j++) p[i + j] = (u8)rnd();                       /* noise */
        else if (m == 1) for (size_t j = 0; j < run; j++) p[i + j] = "the quick brown fox "[rnd() % 20]; /* text-ish */
        else if (m == 2) memset(p + i, (u8)rnd(), run);                                          /* run */
        else for (size_t j = 0; j < run; j++) p[i + j] = i + j >= 1000 ? p[i + j - 1 - rnd() % 1000] : (u8)rnd();   /* repeats */
        i += run;
    }
}
static void t_roundtrip(void) {
    size_t sizes[] = { 0, 1, 2, 15, 16, 17, 31, 32, 33, 64, 100, 127, 128, 129, 200, 1000, 4096, 70000, 300000 };
    int bad = 0, cnt = 0;
    LZ6HC2_cctx* c = LZ6HC2_cctx_create();
    for (size_t si = 0; si < sizeof sizes / sizeof *sizes; si++) for (int kind = -1; kind < 4; kind++) for (int l = 1; l <= 15; l++) for (int sb = 0; sb < 3; sb++) {
        size_t n = sizes[si];
        if (n >= 70000 && (l % 3 != 0 || kind != -1)) continue;   /* keep it quick */
        u8* s = malloc(n ? n : 1); gen(s, n, kind);
        LZ6HC2_params p; LZ6HC2_level_params(l, &p);
        if (sb == 1) { p.sblog = 10; p.rawrel = 32; p.rawseq = 8; }    /* many small segments, many raw */
        if (sb == 2) { p.sblog = 0; }
        size_t cap = LZ6HC2_bound(n); u8* d = malloc(cap);
        size_t cn = LZ6HC2_compress_params(c, &p, s, n, d, cap);
        u8* x = malloc(cn ? cn : 1); memcpy(x, d, cn); u8* y = malloc(n ? n : 1);
        long r = cn ? LZ6HC2_decompress(x, cn, y, n) : -9;
        cnt++;
        if (r != (long)n || memcmp(s, y, n)) { bad++; if (bad < 10) printf("FAIL roundtrip n %zu kind %d level %d sb %d: cn %zu r %ld\n", n, kind, l, sb, cn, r); }
        /* the one-shot API must give the same bytes */
        if (sb == 0 && n <= 4096) { u8* d2 = malloc(cap); size_t cn2 = LZ6HC2_compress_once(l, s, n, d2, cap); if (cn2 != cn || memcmp(d, d2, cn)) { bad++; printf("FAIL one-shot differs n %zu level %d\n", n, l); } free(d2); }
        free(s); free(d); free(x); free(y);
    }
    LZ6HC2_cctx_free(c);
    runs++; if (bad) fails++;
    printf("%s roundtrip: %d cases, %d failures\n", bad ? "FAIL" : "ok  ", cnt, bad);
}

/* v9 (judge A1): n and osize are capped at LZ6HC2_MAXBLOCK_U (16 MiB) by the decoder, so its long result never wraps on a
 * 32-bit long (i386, Win64); LZ6HC2_decoded_size and LZ6HC2_decompress_cap (the frame's capacity-only interface). */
static void t_limits(void) {
    size_t const M = LZ6HC2_MAXBLOCK_U;
    u8* big = malloc(M + 2); u8* out = malloc(M + 1); u8 one[1];
    memset(big, 0, M + 2); for (size_t i = 0; i < M + 1; i++) big[1 + i] = (u8)(i * 7 + (i >> 9));
    big[0] = 0;   /* RAW */
    expect("RAW n = 16 MiB (valid)", LZ6HC2_decompress(big, M + 1, out, M), (long)M);
    runs++; if (memcmp(out, big + 1, M)) { fails++; printf("FAIL RAW 16 MiB output\n"); }
    expect("RAW n = 16 MiB + 1", LZ6HC2_decompress(big, M + 2, out, M + 1), -1);
    expect("decoded_size RAW 16 MiB", LZ6HC2_decoded_size(big, M + 1), (long)M);
    expect("decoded_size RAW 16 MiB + 1", LZ6HC2_decoded_size(big, M + 2), -1);
    free(big); free(out);
    {   /* LZ block of one stored segment of 16 MiB + 1 bytes: well formed, but above the limit */
        buf b = { 0 }; bput(&b, 1); bvar(&b, M + 1); bvar(&b, (M + 1) << 1 | 1); bfill(&b, 'a', M + 1);
        expect("LZ osize 16 MiB + 1 (stored)", dec(&b, M + 1, 0), -1);
        expect("decoded_size LZ 16 MiB + 1", LZ6HC2_decoded_size(b.b, b.n), -1);
        free(b.b);
    }
    {   /* osize 2^31 and 2^32 - 1 with n equal: rejected before dst is touched (dst is 1 byte here) */
        buf b = { 0 }; bput(&b, 1); bvar(&b, 0x80000000ul); bvar(&b, 1 << 1 | 1); bput(&b, 'a');
        expect("LZ osize 2^31, n 2^31", LZ6HC2_decompress(b.b, b.n, one, (size_t)0x80000000ul), -1);
        free(b.b);
        memset(&b, 0, sizeof b); bput(&b, 1); bvar(&b, 0xFFFFFFFFul); bvar(&b, 1 << 1 | 1); bput(&b, 'a');
        expect("LZ osize 2^32-1, n 2^32-1", LZ6HC2_decompress(b.b, b.n, one, (size_t)0xFFFFFFFFul), -1);
        expect("decoded_size osize 2^32-1", LZ6HC2_decoded_size(b.b, b.n), -1);
        free(b.b);
    }
    {   /* capacity API on a small valid block: LZ, one literal-only segment of 40 bytes */
        buf b = { 0 }; bput(&b, 1); bvar(&b, 40); blz(&b, 40, 0, 0, 40); for (int i = 0; i < 40; i++) bput(&b, (u8)('A' + i));
        u8* x = malloc(b.n); memcpy(x, b.b, b.n);
        expect("decoded_size LZ 40", LZ6HC2_decoded_size(x, b.n), 40);
        expect("decoded_size truncated varint", LZ6HC2_decoded_size("\x01\x85", 2), -1);
        expect("decoded_size type 2", LZ6HC2_decoded_size("\x02\x05", 2), -1);
        expect("decoded_size empty", LZ6HC2_decoded_size(x, 0), -1);
        for (size_t cap = 38; cap <= 42; cap++) {
            u8* y = malloc(cap); long r = LZ6HC2_decompress_cap(x, b.n, y, cap);
            char nm[64]; snprintf(nm, sizeof nm, "decompress_cap cap %zu (osize 40)", cap);
            expect(nm, r, cap < 40 ? -1 : 40);
            if (r == 40) { runs++; if (memcmp(y, b.b + b.n - 40, 40)) { fails++; printf("FAIL cap output\n"); } }
            free(y);
        }
        x[0] = 0;   /* now a RAW block of b.n - 1 bytes */
        { u8* y = malloc(b.n - 1); expect("decompress_cap RAW", LZ6HC2_decompress_cap(x, b.n, y, b.n - 1), (long)(b.n - 1)); free(y); }
        { u8* y = malloc(b.n - 2); expect("decompress_cap RAW cap - 1", LZ6HC2_decompress_cap(x, b.n, y, b.n - 2), -1); free(y); }
        free(x); free(b.b);
    }
}

int main(void) {
    t_poc_s2();
    t_poc_s2_safe_one();
    t_valid_fast();
    t_segments();
    t_roundtrip();
    t_limits();
    printf("%d tests, %d failed\n", runs, fails);
    return fails != 0;
}
