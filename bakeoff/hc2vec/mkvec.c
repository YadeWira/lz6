/* mkvec.c: hand assembler of the hc v2 test vectors (bakeoff/hc2vec). It shares no code with the library: blocks are
 * built field by field from lz6_HC2_format.md, and the original is computed by the assembler as it places each
 * literal and match.
 *   mkvec OUTDIR     writes OUTDIR/a_NAME.hc2 + a_NAME.orig (valid blocks) and OUTDIR/x_NAME.hc2 + x_NAME.size (blocks a
 *                    decoder must reject; .size holds the n to decode them with, in decimal), and prints one manifest
 *                    line per vector: name, then what it contains. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef unsigned char u8;
typedef struct { u8* b; size_t n, cap; } buf;
static void bp(buf* b, unsigned v) { if (b->n == b->cap) { b->cap = b->cap ? 2 * b->cap : 1024; b->b = (u8*)realloc(b->b, b->cap); if (!b->b) exit(3); } b->b[b->n++] = (u8)v; }
static void bv(buf* b, uint64_t v) { while (v >= 128) { bp(b, (unsigned)(v & 127) | 128); v >>= 7; } bp(b, (unsigned)v); }
static void bm(buf* b, const u8* p, size_t n) { size_t i; for (i = 0; i < n; i++) bp(b, p[i]); }
/* section 4 table: rep0 rep1 o8 o16 o24 */
enum { REP0, REP1, O8, O16, O24 };
static const unsigned NLL[5] = {4,4,4,4,4}, NML[5] = {16,8,8,16,16}, LLB[5] = {1,0,0,0,0}, MM[5] = {3,3,3,4,5}, OSZ[5] = {0,0,1,2,3}, BASE[5] = {0,64,96,128,192};
static void ext(buf* s, uint64_t v) { if (v < 255) bp(s, (unsigned)v); else { v -= 255; bp(s, 255); bp(s, v & 255); bp(s, (v >> 8) & 255); bp(s, (v >> 16) & 255); } }

/* the block being assembled, with its output */
static buf blk, out, tk, sd, lt;
static uint64_t rep0, rep1, segstart, nseq;
static uint32_t lcg = 12345;
static u8 lit(void) { lcg = lcg * 1103515245u + 12345u; return (u8)('a' + (lcg >> 16) % 26); }
static void begin(void) { blk.n = out.n = 0; rep0 = rep1 = 1; }
static void lzbegin(void) { tk.n = sd.n = lt.n = 0; nseq = 0; segstart = out.n; }
/* one sequence: kind k, ll literals (random letters), match ml at offset off (ignored for rep kinds) */
static void seq(int k, uint64_t ll, uint64_t ml, uint64_t off) {
    uint64_t a = ll - LLB[k], b = ml - MM[k], i, o;
    unsigned ac = a >= NLL[k] - 1 ? NLL[k] - 1 : (unsigned)a, bc = b >= NML[k] - 1 ? NML[k] - 1 : (unsigned)b;
    bp(&tk, BASE[k] + ac * NML[k] + bc); nseq++;
    for (i = 0; i < OSZ[k]; i++) bp(&sd, (unsigned)(off >> (8 * i)) & 255);
    if (ac == NLL[k] - 1) ext(&sd, a - ac);
    if (bc == NML[k] - 1) ext(&sd, b - bc);
    if (k >= O8) { rep1 = rep0; rep0 = off; o = off; }
    else if (k == REP1) { o = rep1; rep1 = rep0; rep0 = o; }
    else o = rep0;
    for (i = 0; i < ll; i++) { u8 c = lit(); bp(&lt, c); bp(&out, c); }
    if (o == 0 || o > out.n) { fprintf(stderr, "assembler: offset %llu at %zu\n", (unsigned long long)o, out.n); exit(3); }
    for (i = 0; i < ml; i++) bp(&out, out.b[out.n - o]);
}
static void tail(size_t n) { size_t i; for (i = 0; i < n; i++) { u8 c = lit(); bp(&lt, c); bp(&out, c); } }
static void lzend(buf* hdr) {   /* segment header into hdr, then the streams */
    bv(hdr, (out.n - segstart) << 1); bv(hdr, nseq); bv(hdr, sd.n); bv(hdr, lt.n);
    bm(hdr, tk.b, tk.n); bm(hdr, sd.b, sd.n); bm(hdr, lt.b, lt.n);
}
static void stored(buf* hdr, size_t n) { size_t i; bv(hdr, (uint64_t)n << 1 | 1); for (i = 0; i < n; i++) { u8 c = (u8)(i * 7 + 3); bp(hdr, c); bp(&out, c); } }

static const char* dir;
static void wr(const char* name, const char* ext_, const u8* p, size_t n) {
    char fn[1024]; FILE* f; snprintf(fn, sizeof fn, "%s/%s.%s", dir, name, ext_);
    f = fopen(fn, "wb"); if (!f || (n && fwrite(p, 1, n, f) != n) || fclose(f)) { perror(fn); exit(2); }
}
/* body = the segments; the block = type 1, varint osize, body */
static void emit_lz(const char* name, buf* body, const char* what) {
    buf b = {0}; bp(&b, 1); bv(&b, out.n); bm(&b, body->b, body->n);
    wr(name, "hc2", b.b, b.n); wr(name, "orig", out.b, out.n); printf("%s\t%s\n", name, what); free(b.b); body->n = 0;
}
static void emit_bad(const char* name, const u8* p, size_t n, size_t dn, const char* what) {
    char s[32]; int k = snprintf(s, sizeof s, "%zu\n", dn); wr(name, "hc2", p, n); wr(name, "size", (const u8*)s, (size_t)k);
    printf("%s\t%s\n", name, what);
}

int main(int argc, char** argv) {
    buf body = {0}, b = {0}; int k; size_t i;
    if (argc != 2) { fprintf(stderr, "usage: mkvec OUTDIR\n"); return 2; }
    dir = argv[1];

    /* ---- valid blocks ---- */
    begin(); b.n = 0; bp(&b, 0); for (i = 0; i < 100; i++) { bp(&b, (unsigned)i * 3); bp(&out, (unsigned)i * 3); }
    wr("a_raw", "hc2", b.b, b.n); wr("a_raw", "orig", out.b, out.n); printf("a_raw\tRAW block (type 0), 100 bytes\n");
    begin(); b.n = 0; bp(&b, 0); wr("a_raw_empty", "hc2", b.b, b.n); wr("a_raw_empty", "orig", out.b, 0); printf("a_raw_empty\tRAW block of 0 bytes (cn = 1)\n");
    begin(); b.n = 0; bp(&b, 1); bp(&b, 0); wr("a_lz_empty", "hc2", b.b, b.n); wr("a_lz_empty", "orig", out.b, 0); printf("a_lz_empty\tLZ block with osize 0 and no segment (2 bytes)\n");
    begin(); stored(&body, 77); emit_lz("a_stored_only", &body, "LZ block of one stored segment (77 bytes)");
    begin(); lzbegin(); tail(40); lzend(&body); emit_lz("a_trailing_only", &body, "LZ segment with nseq 0: 40 trailing literals");
    /* every kind */
    begin(); lzbegin(); seq(O8, 10, 6, 7); seq(REP0, 2, 5, 0); seq(O16, 3, 9, 300 > out.n ? out.n : 300); seq(REP1, 0, 4, 0); seq(O24, 1, 7, 17); seq(REP1, 2, 3, 0); seq(REP0, 1, 3, 0); tail(5); lzend(&body);
    emit_lz("a_all_kinds", &body, "one sequence of each kind (o8 rep0 o16 rep1 o24 rep1 rep0); reps swap on rep1");
    /* every token value: 256 sequences, one per token, lengths at each code; extension values 0 */
    begin(); lzbegin(); tail(0);
    seq(O8, 40, 3, 13);   /* history */
    for (k = 0; k < 5; k++) { unsigned a, bb;
        for (a = 0; a < NLL[k]; a++) for (bb = 0; bb < NML[k]; bb++) {
            uint64_t ll = LLB[k] + a, ml = MM[k] + bb, off = k == O8 ? 1 + (a * 8 + bb) % 200 : k == O16 ? 257 + a * 16 + bb : k == O24 ? 300 + a * 16 + bb : 0;
            if (k >= O8 && off > out.n + ll) off = out.n + ll;
            seq(k, ll, ml, off);
        } }
    tail(3); lzend(&body); emit_lz("a_every_token", &body, "every token 0..255 once, at its own length codes (extensions 0)");
    /* extensions */
    begin(); lzbegin(); seq(O8, 3 + 254, 3, 1); seq(O16, 3 + 255, 4 + 15 + 255, 2); seq(O24, 3 + 255 + 70000, 5 + 15 + 254, 3); seq(REP0, 1 + 3 + 1000, 3 + 15 + 300000, 0); tail(1); lzend(&body);
    emit_lz("a_extensions", &body, "length extensions: 254 (1 byte), 255 + 0 and 255 + u24 (4 bytes), literal and match");
    /* overlapping matches */
    begin(); lzbegin(); seq(O8, 1, 100, 1); seq(O8, 2, 50, 2); seq(O8, 3, 33, 3); seq(O8, 1, 4000, 17); seq(O16, 0, 20, 31); tail(2); lzend(&body);
    emit_lz("a_overlap", &body, "matches with off < ml (offsets 1, 2, 3, 17, 31) repeat their pattern");
    /* offset equal to pos */
    begin(); lzbegin(); seq(O8, 20, 10, 20); seq(O16, 2, 8, 32); tail(4); lzend(&body);
    emit_lz("a_offset_eq_pos", &body, "matches whose offset equals the block position (copy from byte 0)");
    /* initial reps = 1 */
    begin(); lzbegin(); seq(REP0, 1, 9, 0); seq(REP1, 0, 3, 0); tail(1); lzend(&body);
    emit_lz("a_initial_reps", &body, "rep0 and rep1 used before any offset: both start at 1");
    /* o16 / o24 with small offsets (valid even though an encoder would use o8) */
    begin(); lzbegin(); seq(O8, 30, 3, 9); seq(O16, 1, 6, 5); seq(O24, 1, 6, 7); seq(O24, 1, 9, 1); tail(1); lzend(&body);
    emit_lz("a_wide_small_offsets", &body, "o16 and o24 tokens carrying offsets below 256");
    /* segments: LZ, stored, LZ with reps carried and matches into the stored segment */
    begin(); lzbegin(); seq(O8, 30, 10, 25); seq(O16, 3, 20, 33); tail(7); lzend(&body);
    stored(&body, 300);
    lzbegin(); seq(REP0, 1, 12, 0); seq(REP1, 2, 9, 0); seq(O16, 1, 40, 250); seq(O24, 0, 30, out.n - 5); tail(9); lzend(&body);
    stored(&body, 1);
    lzbegin(); seq(REP1, 1, 5, 0); tail(3); lzend(&body);
    emit_lz("a_segments", &body, "LZ, stored, LZ, stored (1 byte), LZ: reps carried across segments, matches into stored data");
    /* long offsets: 300 KB of output, o24 offsets up to about 290000 */
    begin(); lzbegin(); tail(0); seq(O8, 255, 3, 200);
    while (out.n < 300000 - 7000) { uint64_t o = out.n > 65536 ? out.n - 1000 - (out.n % 777) : out.n / 2 + 1; seq(o >= 65536 ? O24 : O16, 7, 6000, o); }
    tail(16); lzend(&body); emit_lz("a_long_offsets", &body, "300 KB of output: o16 and o24 offsets up to about 290000, 6000-byte matches");
    /* non-minimal varints */
    begin(); b.n = 0; bp(&b, 1); bp(&b, 0x85); bp(&b, 0x80); bp(&b, 0x80); bp(&b, 0x80); bp(&b, 0x00); bp(&b, 0x8B); bp(&b, 0x00);
    for (i = 0; i < 5; i++) { bp(&b, 9); bp(&out, 9); }
    wr("a_varint_nonminimal", "hc2", b.b, b.n); wr("a_varint_nonminimal", "orig", out.b, out.n); printf("a_varint_nonminimal\tosize as a 5-byte varint and a 2-byte segment header (non-minimal, valid)\n");
    /* 16 MiB block: the maximum osize; mostly one long rep match */
    begin(); lzbegin(); seq(O8, 16, 3, 16); seq(REP0, 1, (16u << 20) - 16 - 3 - 1 - 7, 0); tail(7); lzend(&body);
    emit_lz("a_max_osize", &body, "osize = 2^24 (the limit): one 16 MiB repeat");

    /* ---- invalid blocks: each must be rejected with the given n ---- */
#define BAD(name, dn, what) emit_bad(name, b.b, b.n, dn, what)
    b.n = 0; BAD("x_cn0", 0, "empty input (cn = 0)");
    b.n = 0; bp(&b, 2); bp(&b, 0); BAD("x_type2", 1, "block type 2");
    b.n = 0; bp(&b, 0); for (i = 0; i < 10; i++) bp(&b, 1); BAD("x_raw_short", 11, "RAW with cn != n + 1 (n = 11)");
    b.n = 0; bp(&b, 1); bv(&b, 5); bv(&b, 5 << 1 | 1); for (i = 0; i < 5; i++) bp(&b, 1); BAD("x_osize_ne_n", 6, "osize 5, n 6");
    b.n = 0; bp(&b, 1); bv(&b, 5); bv(&b, 5 << 1 | 1); for (i = 0; i < 5; i++) bp(&b, 1); bp(&b, 0); BAD("x_trailing", 5, "a byte after the last segment");
    b.n = 0; bp(&b, 1); bv(&b, 5); bv(&b, 0); BAD("x_seglen0", 5, "segment of length 0");
    b.n = 0; bp(&b, 1); bv(&b, 5); bv(&b, 6 << 1 | 1); for (i = 0; i < 6; i++) bp(&b, 1); BAD("x_seg_past_osize", 5, "segment longer than osize");
    b.n = 0; bp(&b, 1); bv(&b, 5); bv(&b, 5 << 1 | 1); for (i = 0; i < 4; i++) bp(&b, 1); BAD("x_stored_truncated", 5, "stored segment cut short");
    b.n = 0; bp(&b, 1); bp(&b, 0x85); bp(&b, 0x80); bp(&b, 0x80); bp(&b, 0x80); bp(&b, 0x10); bv(&b, 5 << 1 | 1); for (i = 0; i < 5; i++) bp(&b, 9); BAD("x_varint_2p32", 5, "osize varint >= 2^32 (5th byte has bit 4 set)");
    b.n = 0; bp(&b, 1); bp(&b, 0x85); bp(&b, 0x80); bp(&b, 0x80); bp(&b, 0x80); bp(&b, 0x80); bp(&b, 0x00); bv(&b, 5 << 1 | 1); for (i = 0; i < 5; i++) bp(&b, 9); BAD("x_varint_6bytes", 5, "osize varint of 6 bytes");
    b.n = 0; bp(&b, 1); bp(&b, 0x85); BAD("x_varint_truncated", 5, "block ends inside the osize varint (0x85)");
    b.n = 0; bp(&b, 1); bv(&b, (16u << 20) + 1); bv(&b, (uint64_t)((16u << 20) + 1) << 1 | 1); BAD("x_osize_over_16m", (16u << 20) + 1, "osize 2^24 + 1 (over the limit; the block is cut short too)");
    /* LZ-level errors: built with the assembler, then damaged */
    { size_t at;
      begin(); lzbegin(); seq(O8, 10, 6, 7); seq(O8, 2, 5, 11); tail(4); lzend(&body); b.n = 0; bp(&b, 1); bv(&b, out.n); at = b.n; bm(&b, body.b, body.n); body.n = 0;
      /* the second offset (side byte 1) made larger than the position */
      { size_t p = at; while (b.b[p] & 128) p++; p++; /* h */ p++; p++; p++; /* nseq slen llen (1 byte each) */ p += 2; /* tokens */ b.b[p + 1] = 200; }
      BAD("x_offset_past_start", out.n, "an o8 offset larger than the block position");
      begin(); lzbegin(); seq(O8, 10, 6, 7); seq(O8, 2, 5, 11); tail(4); lzend(&body); b.n = 0; bp(&b, 1); bv(&b, out.n); at = b.n; bm(&b, body.b, body.n); body.n = 0;
      { size_t p = at; while (b.b[p] & 128) p++; p++; p += 3; p += 2; b.b[p] = 0; }
      BAD("x_offset_zero", out.n, "an o8 offset of 0");
      begin(); lzbegin(); seq(REP0, 1, 3, 0); tail(4); lzend(&body); b.n = 0; bp(&b, 1); bv(&b, out.n); bm(&b, body.b, body.n); body.n = 0;
      b.b[b.n - 4 - 1 - 1] = 64; /* the token: rep1 ll0 ml3 at position 0 (rep1 = 1 > pos 0) */
      BAD("x_rep_at_pos0", out.n, "a rep1 match at block position 0 (offset 1 > position 0)");
      begin(); lzbegin(); seq(O8, 10, 6, 7); tail(4); lzend(&body); b.n = 0; bp(&b, 1); bv(&b, out.n - 1); bm(&b, body.b, body.n); body.n = 0;
      { size_t p = 1; while (b.b[p] & 128) p++; p++; b.b[p] = (unsigned)((out.n - 1) << 1); }   /* segment 1 byte shorter than its sequences */
      BAD("x_match_past_segment", out.n - 1, "trailing literals and lengths overrun the segment end");
      begin(); lzbegin(); seq(O8, 10, 6, 7); tail(4); lzend(&body); b.n = 0; bp(&b, 1); bv(&b, out.n); at = b.n; bm(&b, body.b, body.n); body.n = 0;
      b.b[at + 2] = 2; b.b[at + 3]--;   /* slen 1 -> 2, llen - 1: one side byte left over */
      BAD("x_side_left_over", out.n, "the side stream is not consumed exactly");
      begin(); lzbegin(); seq(O8, 10, 6, 7); tail(4); lzend(&body); b.n = 0; bp(&b, 1); bv(&b, out.n); at = b.n; bm(&b, body.b, body.n); body.n = 0;
      b.b[at + 1] = 2;   /* nseq 1 -> 2 */
      BAD("x_nseq_too_big", out.n, "nseq larger than the tokens present");
      begin(); lzbegin(); seq(O8, 300, 6, 7); tail(4); lzend(&body); b.n = 0; bp(&b, 1); bv(&b, out.n); bm(&b, body.b, body.n); body.n = 0;
      b.n -= 10; BAD("x_lz_truncated", out.n, "LZ block cut 10 bytes short");
    }
    free(body.b); free(b.b); free(out.b); free(blk.b); free(tk.b); free(sd.b); free(lt.b);
    return 0;
}
