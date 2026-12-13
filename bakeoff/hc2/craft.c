/* bakeoff/hc2/craft.c: hc v2 test, from the development tree (v8/judge/craft/craft.c), names of the lz6 port. */
/* craft.c (judge): hand-crafted hc v2 blocks aimed at the decoder's fast loop limits and checked paths. Each block is
 * decoded by LZ6HC2_decompress and by jref (lz6_HC2_format.md oracle) from exact-size heap buffers (ASAN/UBSan builds: craft,
 * craft_m32). A case passes when both agree, the result matches the expected one (when given) and no sanitizer fires.
 * Also a sweep: every short block built from sequences placed at the fast-loop limits. Usage: craft [-w DIR] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "hc2test.h"
long jref_decompress(const void* src, size_t cn, void* dst, size_t n);
typedef unsigned char u8;
typedef struct { u8* b; size_t n, cap; } buf;
static void bp(buf* b, u8 v) { if (b->n == b->cap) { b->cap = b->cap ? 2 * b->cap : 1024; b->b = realloc(b->b, b->cap); } b->b[b->n++] = v; }
static void bv(buf* b, uint64_t v) { while (v >= 128) { bp(b, (u8)(v | 128)); v >>= 7; } bp(b, (u8)v); }
static void braw(buf* b, const void* p, size_t n) { for (size_t i = 0; i < n; i++) bp(b, ((const u8*)p)[i]); }
static void bfill(buf* b, u8 v, size_t n) { for (size_t i = 0; i < n; i++) bp(b, v); }
static const unsigned NLL[5] = {4,4,4,4,4}, NML[5] = {16,8,8,16,16}, LLB[5] = {1,0,0,0,0}, MM[5] = {3,3,3,4,5}, OSZ[5] = {0,0,1,2,3}, BASE[5] = {0,64,96,128,192};
static void ext(buf* s, uint64_t v) { if (v < 255) bp(s, (u8)v); else { v -= 255; bp(s, 255); bp(s, v & 255); bp(s, (v >> 8) & 255); bp(s, (v >> 16) & 255); } }
/* LZ segment builder */
typedef struct { buf tk, sd, lt; } seg;
static void sq(seg* g, int k, uint64_t ll, uint64_t ml, uint64_t off, u8 litbyte) {
    uint64_t a = ll - LLB[k], b = ml - MM[k];
    unsigned ac = a >= NLL[k] - 1 ? NLL[k] - 1 : (unsigned)a, bc = b >= NML[k] - 1 ? NML[k] - 1 : (unsigned)b;
    bp(&g->tk, (u8)(BASE[k] + ac * NML[k] + bc));
    for (unsigned j = 0; j < OSZ[k]; j++) bp(&g->sd, (u8)(off >> (8 * j)));
    if (ac == NLL[k] - 1) ext(&g->sd, a - ac);
    if (bc == NML[k] - 1) ext(&g->sd, b - bc);
    if (ll < 100000000) bfill(&g->lt, litbyte, ll);
}
static void segout(buf* blk, seg* g, uint64_t len, long dn, long ds, long dl) {
    bv(blk, len << 1); bv(blk, g->tk.n + dn); bv(blk, g->sd.n + ds); bv(blk, g->lt.n + dl);
    braw(blk, g->tk.b, g->tk.n); braw(blk, g->sd.b, g->sd.n); braw(blk, g->lt.b, g->lt.n);
    free(g->tk.b); free(g->sd.b); free(g->lt.b); memset(g, 0, sizeof *g);
}
static int fails, runs; static const char* wdir;
/* expect: 1 valid, 0 invalid, -1 either (only agreement checked) */
static void check(const char* name, buf* blk, size_t n, int expect) {
    u8* s = malloc(blk->n ? blk->n : 1); memcpy(s, blk->b, blk->n);
    u8* d1 = malloc(n ? n : 1); u8* d2 = malloc(n ? n : 1);
    long a = LZ6HC2_decompress(s, blk->n, d1, n), b = jref_decompress(s, blk->n, d2, n);
    int bad = (a < 0) != (b < 0) || (a >= 0 && memcmp(d1, d2, n)) || (expect >= 0 && (a >= 0) != expect);
    runs++;
    if (bad || name[0] != '.') printf("%-4s %-60s hc2v %ld jref %ld (n %zu cn %zu)\n", bad ? "FAIL" : "ok", name, a, b, n, blk->n);
    if (bad) fails++;
    if (wdir && name[0] != '.') { char p[512]; snprintf(p, sizeof p, "%s/%s.bin", wdir, name); FILE* f = fopen(p, "wb"); if (f) { fwrite(s, 1, blk->n, f); fclose(f); } }
    free(s); free(d1); free(d2); blk->n = 0;
}
static void hdr(buf* b, size_t n) { b->n = 0; bp(b, 1); bv(b, n); }

int main(int argc, char** argv) {
    if (argc > 2 && !strcmp(argv[1], "-w")) wdir = argv[2];
    buf B = {0}; seg g = {0};
    /* 1: side stream too short; the fast loop reads offsets from the literal stream, then the tokens end */
    { size_t L = 2000; hdr(&B, L); bv(&B, L << 1); size_t nt = 60;
      bv(&B, nt); bv(&B, 1); bv(&B, L - nt * 4 - 16 + 0);
      size_t lit = L - nt * 4; (void)lit;
      for (size_t i = 0; i < nt; i++) bp(&B, (u8)(BASE[2] + 0 * 8 + 1));   /* o8 ll0 ml4 */
      bp(&B, 1); bfill(&B, 1, L - nt * 4 - 16);
      check("c01_side_short_fast_reads_literals", &B, L, 0); }
    /* 2: as 1, then a long literal (fast loop -> safe_one with sd > sdend) */
    { size_t L = 4000; hdr(&B, L); bv(&B, L << 1); size_t nt = 40;
      bv(&B, nt + 1); bv(&B, 1); bv(&B, 3000);
      for (size_t i = 0; i < nt; i++) bp(&B, (u8)(BASE[2] + 1));
      bp(&B, (u8)(BASE[3] + 3 * 16 + 0));   /* o16, ll ext */
      bp(&B, 1); for (size_t i = 0; i < 3000; i++) bp(&B, (u8)(i % 7 == 0 ? 255 : 200));
      check("c02_side_short_then_long_literal_safe_one", &B, L, 0); }
    /* 3: huge literal extension (255 + 0xFFFFFF) in the fast loop */
    { size_t L = 1000; hdr(&B, L); sq(&g, 1, 16, 3, 0, 'a'); for (int i = 0; i < 20; i++) sq(&g, 1, 2, 3, 0, 'b');
      g.sd.n = 0; /* rebuild with an explicit huge ext on a token in the middle */
      free(g.tk.b); free(g.sd.b); free(g.lt.b); memset(&g, 0, sizeof g);
      sq(&g, 2, 20, 10, 5, 'x'); for (int i = 0; i < 10; i++) sq(&g, 1, 3, 10, 0, 'y');
      sq(&g, 1, 3 + 255 + 0xFFFFFF, 3, 0, 'z');
      for (int i = 0; i < 10; i++) sq(&g, 1, 3, 10, 0, 'y');
      bfill(&g.lt, 'q', 200); segout(&B, &g, L, 0, 0, 0);
      check("c03_huge_ll_ext_in_fast_loop", &B, L, 0); }
    /* 4: huge match extension in the fast loop */
    { size_t L = 1000; hdr(&B, L); sq(&g, 2, 20, 10, 5, 'x'); for (int i = 0; i < 10; i++) sq(&g, 1, 3, 10, 0, 'y');
      sq(&g, 1, 3, 3 + 255 + 0xFFFFFF, 0, 'z'); for (int i = 0; i < 10; i++) sq(&g, 1, 3, 10, 0, 'y');
      bfill(&g.lt, 'q', 200); segout(&B, &g, L, 0, 0, 0); check("c04_huge_ml_ext_in_fast_loop", &B, L, 0); }
    /* 5/6: offset == pos (valid) and pos + 1 (invalid), fast loop, o16 */
    for (int d = 0; d < 2; d++) { size_t L = 600; hdr(&B, L); sq(&g, 2, 40, 10, 7, 'a'); sq(&g, 3, 2, 20, 0, 'b');
      uint64_t pos = 40 + 10 + 2 + 20 + 5; sq(&g, 3, 5, 30, pos + d, 'c');
      uint64_t done = pos + 30; for (int i = 0; i < 12; i++) { sq(&g, 1, 2, 10, 0, 'd'); done += 12; }
      bfill(&g.lt, 'e', L - done); segout(&B, &g, L, 0, 0, 0);
      /* the 2nd sequence has offset 0: patch it to 1 */
      check(d ? "c06_offset_pos_plus_1" : "c05_offset_eq_pos_fast_loop_o0_reject", &B, L, d ? 0 : 0); }
    /* 7: same as 5 with a valid 2nd offset */
    { size_t L = 600; hdr(&B, L); sq(&g, 2, 40, 10, 7, 'a'); sq(&g, 3, 2, 20, 300 - 300 + 50, 'b');
      uint64_t pos = 40 + 10 + 2 + 20 + 5; sq(&g, 3, 5, 30, pos, 'c');
      uint64_t done = pos + 30; for (int i = 0; i < 12; i++) { sq(&g, 1, 2, 10, 0, 'd'); done += 12; }
      bfill(&g.lt, 'e', L - done); segout(&B, &g, L, 0, 0, 0); check("c07_offset_eq_pos_valid", &B, L, 1); }
    /* 8: initial rep0 = 1 at pos 0 (invalid), at pos 1 (valid) */
    { hdr(&B, 10); sq(&g, 1, 0, 3, 0, 'a'); bfill(&g.lt, 'b', 7); segout(&B, &g, 10, 0, 0, 0); check("c08_rep1_at_pos0", &B, 10, 0);
      hdr(&B, 10); sq(&g, 0, 1, 3, 0, 'a'); bfill(&g.lt, 'b', 6); segout(&B, &g, 10, 0, 0, 0); check("c08b_rep0_initial_1", &B, 10, 1); }
    /* 9: LZ, stored, LZ: a match into the stored segment, reps carried across, fast loop in the 3rd */
    { size_t L1 = 300, L2 = 300, L3 = 2000, L = L1 + L2 + L3; hdr(&B, L);
      sq(&g, 2, 50, 20, 33, 'a'); for (int i = 0; i < 10; i++) sq(&g, 0, 2, 12, 0, 'b'); bfill(&g.lt, 'c', L1 - 70 - 140); segout(&B, &g, L1, 0, 0, 0);
      bv(&B, L2 << 1 | 1); for (size_t i = 0; i < L2; i++) bp(&B, (u8)(i * 7));
      uint64_t done = 0; sq(&g, 0, 1, 40, 0, 'x'); done += 41; sq(&g, 3, 3, 64, 400, 'y'); done += 67; sq(&g, 1, 3, 30, 0, 'z'); done += 33;
      while (done + 40 < L3) { sq(&g, 4, 3, 20, L1 + 5, 'w'); done += 23; sq(&g, 1, 2, 15, 0, 'v'); done += 17; }
      bfill(&g.lt, 'u', L3 - done); segout(&B, &g, L3, 0, 0, 0); check("c09_match_into_stored_reps_carry", &B, L, 1); }
    /* 10: varints */
    { size_t L = 5; B.n = 0; bp(&B, 1); bp(&B, 0x85); bp(&B, 0x80); bp(&B, 0x00); bv(&B, L << 1 | 1); bfill(&B, 9, L); check("c10_nonminimal_osize", &B, L, 1);
      B.n = 0; bp(&B, 1); bp(&B, 0x85); bp(&B, 0x80); bp(&B, 0x80); bp(&B, 0x80); bp(&B, 0x10); bv(&B, L << 1 | 1); bfill(&B, 9, L); check("c10b_5byte_bit4_set", &B, L, 0);
      B.n = 0; bp(&B, 1); bp(&B, 0x85); bp(&B, 0x80); bp(&B, 0x80); bp(&B, 0x80); bp(&B, 0x00); bv(&B, L << 1 | 1); bfill(&B, 9, L); check("c10c_5byte_ok", &B, L, 1);
      B.n = 0; bp(&B, 1); bp(&B, 0x85); bp(&B, 0x80); bp(&B, 0x80); bp(&B, 0x80); bp(&B, 0x80); bp(&B, 0); bv(&B, L << 1 | 1); bfill(&B, 9, L); check("c10d_6byte", &B, L, 0);
      B.n = 0; bp(&B, 1); bp(&B, 0x85); check("c10e_truncated_after_osize", &B, L, 0);
      B.n = 0; bp(&B, 1); bp(&B, 0x85); bp(&B, 0x80); check("c10f_truncated_varint", &B, L, 0); }
    /* 11: segment length 2^31 - 1, nseq 2^32 - 1, sums overflowing 32 bits */
    { size_t L = 100; hdr(&B, L); bv(&B, 0xFFFFFFFEu); check("c11_seglen_2^31-1", &B, L, 0);
      hdr(&B, L); bv(&B, L << 1); bv(&B, 0xFFFFFFFFu); bv(&B, 0xFFFFFFFFu); bv(&B, 2); bfill(&B, 0, 100); check("c11b_nseq_slen_wrap32", &B, L, 0);
      hdr(&B, L); bv(&B, L << 1 | 1); bfill(&B, 0, 50); check("c11c_stored_short_input", &B, L, 0);
      hdr(&B, 0xFFFFFFFFu); check("c11d_osize_2^32-1_vs_n100", &B, L, 0); }
    /* 12: RAW */
    { B.n = 0; bp(&B, 0); bfill(&B, 3, 10); check("c12_raw_ok", &B, 10, 1); bp(&B, 0); bfill(&B, 3, 10); check("c12b_raw_n_mismatch", &B, 11, 0); bp(&B, 0); bfill(&B, 3, 10); check("c12b2_raw_n_mismatch_lo", &B, 9, 0);
      B.n = 0; bp(&B, 0); check("c12c_raw_empty_ok", &B, 0, 1); B.n = 0; check("c12d_cn0", &B, 0, 0);
      B.n = 0; bp(&B, 2); bfill(&B, 3, 10); check("c12e_type2", &B, 10, 0);
      hdr(&B, 0); check("c12f_lz_empty_ok", &B, 0, 1); hdr(&B, 0); bp(&B, 0); check("c12g_lz_empty_trailing", &B, 0, 0);
      hdr(&B, 5); bv(&B, 5 << 1 | 1); bfill(&B, 1, 5); bp(&B, 7); check("c12h_trailing_byte", &B, 5, 0);
      hdr(&B, 5); bv(&B, 0); check("c12i_seglen0", &B, 5, 0); }
    /* 13: long literal exactly at the fast limits, then a fast 32-byte match; and one byte more */
    for (int extra = 0; extra < 3; extra++) {
        size_t L = 256 + 64 + extra; hdr(&B, L);
        sq(&g, 2, 16, 4, 1, 'a'); sq(&g, 1, 0, 4, 0, 'b'); sq(&g, 1, 0, 4, 0, 'b'); sq(&g, 1, 0, 4, 0, 'b'); /* pos 32 */
        uint64_t pos = 32, ll = (L - 64) - pos;   /* ends at nfast */
        sq(&g, 2, ll, 32, 20, 'c'); pos += ll + 32;
        sq(&g, 1, 0, 3, 0, 'd'); pos += 3;
        bfill(&g.lt, 'e', L - pos); segout(&B, &g, L, 0, 0, 0);
        char nm[64]; snprintf(nm, sizeof nm, "c13_long_literal_at_nfast_%d", extra); check(nm, &B, L, 1); }
    /* 14: matches at the segment end with offsets 1..20 and exact room (SOFF / byte paths) */
    for (int o = 1; o <= 20; o++) for (int ml = 3; ml <= 40; ml += 1) {
        size_t L = 200 + ml; hdr(&B, L); sq(&g, 2, 100, 50, (unsigned)o, 'a'); for (int i = 0; i < 8; i++) sq(&g, 0, 1, 3, 0, 'b');
        uint64_t pos = 150 + 32; sq(&g, 2, L - ml - pos, ml, (unsigned)o, 'c'); segout(&B, &g, L, 0, 0, 0);
        check(".c14", &B, L, 1); }
    /* 15: stream boundaries moved by +-1..4 on a valid fast-loop block */
    for (long dn = -2; dn <= 2; dn++) for (long ds = -4; ds <= 4; ds++) for (long dl = -4; dl <= 4; dl++) {
        size_t L = 3000; hdr(&B, L); uint64_t done = 0; sq(&g, 2, 20, 10, 3, 'a'); done = 30;
        int i = 0; while (done + 60 < L) { int k = i % 5; uint64_t ll = (i * 7) % 20 + LLB[k], ml = MM[k] + (i * 13) % 40;
            uint64_t off = k == 2 ? 1 + i % 200 : k == 3 ? 300 + i % 1000 : k == 4 ? done - 1 : 0; if (k == 4 && done + ll < 70000) off = done + ll > 1 ? 1 + (done + ll) / 2 : 1;
            if (k >= 2 && off > done + ll) off = 1;
            sq(&g, k, ll, ml, off, (u8)('a' + i % 26)); done += ll + ml; i++; }
        bfill(&g.lt, 'z', L - done); segout(&B, &g, L, dn, ds, dl);
        check(".c15", &B, L, (dn | ds | dl) ? -1 : 1); }
    /* 16: smallest fast-loop segment: len 128, literal stream exactly 64 */
    for (size_t L = 120; L <= 140; L++) for (size_t lits = 60; lits <= 70; lits++) {
        hdr(&B, L); uint64_t done = 0, lu = 0; int i = 0;
        while (1) { uint64_t ll = lu + 3 <= lits ? 3 : 0, ml = 3 + i % 5; if (done + ll + ml + (lits - lu - ll) > L || i > 40) break;
            if (ll == 0 && done == 0) break; sq(&g, done ? (ll ? 0 : 1) : 2, ll, ml, 1, 'a' + i % 3); if (!done) { /* fix: first is o8 off 1 */ }
            done += ll + ml; lu += ll; i++; }
        uint64_t tl = L - done; bfill(&g.lt, 't', tl); segout(&B, &g, L, 0, 0, 0); check(".c16", &B, L, -1); }
    printf("%d cases, %d failures\n", runs, fails);
    free(B.b); return fails != 0;
}
