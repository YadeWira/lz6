/* lz6hc2_fast.c: strat 0, LZ4-style greedy (levels 1-3). */
#include "lz6hc2_common.h"
#ifdef LZ6HC2_FSTATS
unsigned long long LZ6HC2_st_probe, LZ6HC2_st_rep, LZ6HC2_st_hit, LZ6HC2_st_rej, LZ6HC2_st_seq, LZ6HC2_st_back, LZ6HC2_st_len;
#define ST(x) (x)
#else
#define ST(x) ((void)0)
#endif

/* Hash entries: position (24 bits) | 8-bit tag of the hashed bytes (blocks <= 16 MB), so most misses need no load of
 * the candidate position. Accelerating search: the step starts at accel and grows by one every 64 failed probes. rep0
 * is checked at every probe. Blocks over 16 MB use an untagged table and a simpler skip.
 * Speed (v8/t_fast NOTES.md): the scan is an always-inline body specialised for the ladder's (hlog, hmin, accel)
 * constants; the emission state (stream pointers, reps, anchor) lives in locals, written back to the context only
 * around a sub-block evaluation (LZ6HC2_sb_end) and at the end, and each token kind has its own emission code with its
 * constants folded. The bytes written are exactly those of LZ6HC2_putseq (same kinds, same rules). */

/* emit one sequence of kind K (the caller checked ml >= mm(K) and the kind rules) */
#define LZ6HC2_FEMIT(K) do { const LZ6HC2_kinddesc* d_ = &LZ6HC2_KD[K]; \
    const u32 lx_ = ll - d_->llb, mx_ = ml - d_->mm; \
    const u32 llc_ = lx_ < d_->nll - 1u ? lx_ : d_->nll - 1u, mlc_ = mx_ < d_->nml - 1u ? mx_ : d_->nml - 1u; \
    *tp++ = (u8)(LZ6HC2_KBASE[K] + llc_ * d_->nml + mlc_); \
    if (d_->osz) { sp[0] = (u8)off; if (d_->osz > 1) sp[1] = (u8)(off >> 8); if (d_->osz > 2) sp[2] = (u8)(off >> 16); sp += d_->osz; } \
    if (LZ6HC2_UNLIKELY(llc_ == d_->nll - 1u)) { u32 v_ = lx_ - llc_; if (v_ < 255) *sp++ = (u8)v_; else { v_ -= 255; sp[0] = 255; sp[1] = (u8)v_; sp[2] = (u8)(v_ >> 8); sp[3] = (u8)(v_ >> 16); sp += 4; } } \
    if (mlc_ == d_->nml - 1u) { u32 v_ = mx_ - mlc_; if (v_ < 255) *sp++ = (u8)v_; else { v_ -= 255; sp[0] = 255; sp[1] = (u8)v_; sp[2] = (u8)(v_ >> 8); sp[3] = (u8)(v_ >> 16); sp += 4; } } \
    if ((K) != LZ6HC2_K_REP0) { r1 = r0; r0 = off; } } while (0)

/* Scan flags fl (the level's depth - 1; depth is unused otherwise by strat 0):
 *   bit 0     no hash insertion at match end - 2 (the hc2s rule; one hash per sequence saved)
 *   bit 2     hash insertion at match start + 1 (better candidates than end - 2 for the same cost)
 *   bits 6..7 skip ramp: the probe step grows by one every 2^rs failed probes, rs = 6 (hc2s), 5, 4, 7
 * mmin (nice, >= 4): minimum new-offset match, minus 1 below 64 KB and minus 2 below 256 (never below the kind's). */
LZ6HC2_INLINE void LZ6HC2_fast_body(LZ6HC2_cctx* w, const u8* s, size_t n, const int hlog, const int hm, const int acc, const int mmin, const int fl) {
    u32* const ht = w->ht; const u8* const end = s + n;
    const size_t ilimit = n - 24;
    size_t ip = 1, anchor = w->anchor;
    u32 r0 = w->rep0, r1 = w->rep1;
    u8 *tp = w->tp, *sp = w->sp, *lp = w->lp;
    size_t sbnext = w->sblen > n ? (size_t)-1 : w->sbstart + w->sblen;
    const int rs = ((fl >> 6) & 3) == 0 ? 6 : ((fl >> 6) & 3) == 1 ? 5 : ((fl >> 6) & 3) == 2 ? 4 : 7;
    const u32 nbase = (u32)acc << rs;
    while (ip < ilimit) {
        size_t fip = ip; u32 nb = nbase, step = (u32)acc, off = 0; size_t c;
        u64 fh = LZ6HC2_hv(s + fip, hm);
        for (;;) {
            u64 hv = fh; ip = fip; fip += step; step = nb++ >> rs;
            if (LZ6HC2_UNLIKELY(fip >= ilimit)) goto out;
            ST(LZ6HC2_st_probe++);
            fh = LZ6HC2_hv(s + fip, hm);
            u32 h = (u32)(hv >> (64 - hlog)), tag = (u32)(hv >> 24) & LZ6HC2_TAGM;
            c = ht[h]; ht[h] = (u32)ip | tag;
            u32 cur = LZ6HC2_rd32(s + ip);
            /* r0 <= ip always: reps start at 1 with ip >= 1, and a rep is an offset used at an earlier position (the
             * sub-block rollback restores reps of an earlier position) */
            if (LZ6HC2_rd32(s + ip - r0) == cur) { off = r0; ST(LZ6HC2_st_rep++); break; }
            if ((c & LZ6HC2_TAGM) == tag && ((c &= 0xFFFFFFu) != 0) && LZ6HC2_rd32(s + c) == cur) { off = (u32)(ip - c); ST(LZ6HC2_st_hit++); break; }
        }
        u32 ml = 4 + LZ6HC2_count(s + ip + 4, s + ip + 4 - off, end);
        {   /* backward extension, at most min(ip - anchor, ip - off) bytes: 8 at a time, then bytewise */
            size_t lim = ip - anchor < ip - off ? ip - anchor : ip - off;
#if LZ6HC2_LE
            while (lim >= 8) {
                u64 x = LZ6HC2_rd64(s + ip - 8) ^ LZ6HC2_rd64(s + ip - 8 - off);
                if (x) { u32 k = (u32)__builtin_clzll(x) >> 3; ip -= k; ml += k; lim = 0; break; }
                ip -= 8; ml += 8; lim -= 8;
            }
#endif
            while (lim && s[ip - 1] == s[ip - 1 - off]) { ip--; ml++; lim--; }
        }
        {   const u32 ll = (u32)(ip - anchor);
            const u32 k = LZ6HC2_kind(off, ll, r0, r1);
            u32 need = LZ6HC2_KD[k].mm;
            if (k >= LZ6HC2_K_O8) { u32 m2 = (u32)mmin - (off < 65536) - (off < 256); if (m2 > need) need = m2; }
            if (ml < need) { ST(LZ6HC2_st_rej++); ip += ml; continue; }
            ST(LZ6HC2_st_seq++); ST(LZ6HC2_st_len += ml);
#ifdef LZ6HC2_DEBUG
            { const u8* p = s + ip; u32 i; if (off == 0 || off >= (1u << 24) || off > ip || ip + 16 > n) abort();
              for (i = 0; i < ml; i++) if (p[i] != p[(long)i - (long)off]) abort(); }
#endif
            switch (k) {
            case LZ6HC2_K_REP0: LZ6HC2_FEMIT(LZ6HC2_K_REP0); break;
            case LZ6HC2_K_REP1: LZ6HC2_FEMIT(LZ6HC2_K_REP1); break;
            case LZ6HC2_K_O8: LZ6HC2_FEMIT(LZ6HC2_K_O8); break;
            case LZ6HC2_K_O16: LZ6HC2_FEMIT(LZ6HC2_K_O16); break;
            default: LZ6HC2_FEMIT(LZ6HC2_K_O24); break;
            }
            { const u8* l = s + anchor; u8* o = lp; u8* e = o + ll; do { LZ6HC2_cp16(o, l); o += 16; l += 16; } while (o < e); lp = e; }
        }
        if ((fl & 4) && ml > 2) { u64 h2 = LZ6HC2_hv(s + ip + 1, hm); ht[h2 >> (64 - hlog)] = (u32)(ip + 1) | ((u32)(h2 >> 24) & LZ6HC2_TAGM); }
        ip += ml; anchor = ip;
        if (LZ6HC2_UNLIKELY(anchor >= sbnext)) {
            w->tp = tp; w->sp = sp; w->lp = lp; w->rep0 = r0; w->rep1 = r1; w->anchor = anchor;
            LZ6HC2_sb_end(w);
            tp = w->tp; sp = w->sp; lp = w->lp; r0 = w->rep0; r1 = w->rep1;
            sbnext = w->sbstart + w->sblen;
        }
        if (!(fl & 1) && ip < ilimit) { u64 h2 = LZ6HC2_hv(s + ip - 2, hm); ht[h2 >> (64 - hlog)] = (u32)(ip - 2) | ((u32)(h2 >> 24) & LZ6HC2_TAGM); }
    }
out:
    w->tp = tp; w->sp = sp; w->lp = lp; w->rep0 = r0; w->rep1 = r1; w->anchor = anchor;
}

/* specialised copies (hlog, hmin, accel, fl) for the level table (lz6hc2_enc.c); mmin 4 (the nice field is 0 there).
 * Any other parameter set runs the generic copy (same output, slower). */
#ifndef LZ6HC2_FAST_SPECS
#define LZ6HC2_FAST_SPECS(X) X(12,5,4,129) X(13,6,2,133) X(13,5,1,133)
#endif
#define LZ6HC2_FX(H, M, A, F) static LZ6HC2_NOINLINE void LZ6HC2_fast_##H##_##M##_##A##_##F(LZ6HC2_cctx* w, const u8* s, size_t n) { LZ6HC2_fast_body(w, s, n, H, M, A, 4, F); }
LZ6HC2_FAST_SPECS(LZ6HC2_FX)
#undef LZ6HC2_FX
static LZ6HC2_NOINLINE void LZ6HC2_fast_gen(LZ6HC2_cctx* w, const u8* s, size_t n) { LZ6HC2_fast_body(w, s, n, w->lv.hlog, w->lv.hmin, w->lv.accel, w->lv.nice, w->lv.depth - 1); }

void LZ6HC2_parse_fast(LZ6HC2_cctx* w, const u8* s, size_t n) {
    /* accel 0 (allowed by LZ6HC2_sanitize) would make the first probes step 0: the position finds itself in the hash
     * table and gives offset 0 (invalid output; found by tests/fast_rt.c, also in v8/core). Strat 0 uses accel >= 1. */
    if (w->lv.accel < 1) w->lv.accel = 1;
    const int hlog = w->lv.hlog, hm = w->lv.hmin, acc = w->lv.accel;
    u32* const ht = w->ht; const u8* const end = s + n;
    size_t ip = 1, anchor = 0;
    if (n < 32) return;
    if (n <= (1u << 24)) {
        const int mm = w->lv.nice;
        const int fl = w->lv.depth - 1;
#define LZ6HC2_FX(H, M, A, F) if (hlog == H && hm == M && acc == A && mm == 4 && fl == F) { LZ6HC2_fast_##H##_##M##_##A##_##F(w, s, n); return; }
        LZ6HC2_FAST_SPECS(LZ6HC2_FX)
#undef LZ6HC2_FX
        LZ6HC2_fast_gen(w, s, n);
        return;
    }
    {
        /* blocks > 16 MiB (untagged positions). Stage 3: the probe step grows by one every 64 failed probes from acc
         * (LZ4 style, as the main path); it was 1 + ((ip - anchor) >> acc), which grows geometrically: at L2-3 a
         * 17 MiB block came out nearly stored (mozilla 17 MiB: L3 17.58 MB vs 8.56 MB for 16 MiB). */
        const size_t ilimit = n - 24; const int hm5 = 5; const u32 nb0 = (u32)acc << 6; u32 nb = nb0;
        while (ip < ilimit) {
            u32 h = LZ6HC2_hash(s + ip, hlog, hm5);
            size_t c = ht[h]; ht[h] = (u32)ip;
            u32 cur = LZ6HC2_rd32(s + ip), off = 0;
            if (w->rep0 <= ip && LZ6HC2_rd32(s + ip - w->rep0) == cur) { off = w->rep0; }
            else if (c && LZ6HC2_rd32(s + c) == cur && ip - c < (1u << 24)) { off = (u32)(ip - c); }
            else { ip += nb++ >> 6; continue; }
            u32 ml = 4 + LZ6HC2_count(s + ip + 4, s + ip + 4 - off, end);
            while (ip > anchor && ip > off && s[ip - 1] == s[ip - 1 - off]) { ip--; ml++; }
            if (ml < LZ6HC2_KD[LZ6HC2_kind(off, (u32)(ip - anchor), w->rep0, w->rep1)].mm) { ip += ml; continue; }
            LZ6HC2_putseq(w, s, ip, ml, off);
            ip += ml; anchor = w->anchor; nb = nb0;
            if (ip < ilimit) ht[LZ6HC2_hash(s + ip - 2, hlog, hm5)] = (u32)(ip - 2);
        }
    }
}
