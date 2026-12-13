#!/usr/bin/env bash
# hc2gate.sh - safety gate for hc v2 (lib/hc2, lz6 --hc). Called by bakeoff/seqgate.sh; can run alone.
# Usage:  bakeoff/hc2/hc2gate.sh WORKDIR
# Builds the tests of bakeoff/hc2 from the repo this script lives in, under ASAN+UBSan (64-bit, and -m32 when the
# toolchain has the 32-bit sanitizer runtime), and runs:
#   poc       test_poc: crafted blocks (every PoC found while hc v2 was developed) decoded from exact-size buffers
#   dec       test_dec: decoder unit checks (truncation, limits, the size query)
#   all       test_all: random parameters of every strategy lz6 carries, one context reused across sizes and levels
#   fastrt    fast_rt: random strat-0 parameters on slices and synthetic data (LZ6HC2_DEBUG match checks)
#   craft     craft and craft9: hand-assembled blocks (fast-loop limits, extensions, offsets, stream boundaries), each
#             decoded by lz6 and by the independent reference decoder bakeoff/hc2vec/jref.c: verdict and output must agree
#   capt      capacity checks of LZ6HC2_decompress_cap
#   diff      generator-driven differential fuzz against jref (bakeoff/fuzz/fz_hc2_diff.c as a plain program)
#   hc2fuzz   mutation fuzz of real blocks (levels 1 4 9 13 15) against jref
#   rt        round trips of the Silesia slices at all 15 levels
#   ctxreuse  one context reused across block sizes and levels gives what a fresh context gives (64-bit)
#   mt        test_mt under ThreadSanitizer: 8 threads, own contexts, output equal to a single-threaded pass
#   frame     hc2frame: hc v2 frames (FLG bit 1, block header bit 29) through the streaming and the per-block decoders, and
#             crafted frame errors
# Prints one PASS/FAIL line per check; exit 0 when all pass.
# Environment: HC2_N (mutants and diff iterations, default 60000), SILESIA, SEQGATE_CPU, CC (as seqgate.sh).
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
H="$ROOT/bakeoff/hc2"
W="${1:?usage: hc2gate.sh WORKDIR}"; mkdir -p "$W" || exit 2
N="${HC2_N:-60000}"
SIL="${SILESIA:-/mnt/IA_LAB/agentes/lz6/silesia}"
CC="${CC:-gcc}"
fail=0
run() { if [ -n "${SEQGATE_CPU:-}" ]; then taskset -c "$SEQGATE_CPU" "$@"; else "$@"; fi; }
note() { echo "$1"; case "$1" in FAIL*) fail=1 ;; esac; }
flat() { tr '\n' ' ' | head -c "$1"; }
L="$ROOT/lib/hc2"
S=("$L/lz6hc2_dec.c" "$L/lz6hc2_enc.c" "$L/lz6hc2_fast.c" "$L/lz6hc2_dfast.c" "$L/lz6hc2_mid.c" "$L/lz6hc2_opt.c")
INC=(-I"$ROOT/lib" -I"$L" -I"$H")
SAN=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -std=gnu99)
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}"

for f in xml mr ooffice samba x-ray dickens; do head -c 1000000 "$SIL/$f" > "$W/$f.s" || { note "FAIL missing $SIL/$f"; exit 1; }; done
SL=("$W"/*.s)

ARCHS=(64)
if $CC "${SAN[@]}" -m32 "${INC[@]}" "$H/test_dec.c" "${S[@]}" -o "$W/probe32" 2> /dev/null; then ARCHS+=(m32); else note "PASS m32: skipped (no 32-bit sanitizer runtime)"; fi

for a in "${ARCHS[@]}"; do
  M=(); [ "$a" = m32 ] && M=(-m32)
  t() { local nm="$1"; shift; out=$(run "$@" 2>&1); rc=$?
        if [ $rc -eq 0 ]; then note "PASS hc2 $nm $a: $(echo "$out" | tail -1 | head -c 160)"; else note "FAIL hc2 $nm $a rc=$rc: $(echo "$out" | grep -v '^ok' | flat 400)"; fi; }
  bb() { local nm="$1"; shift; $CC "${SAN[@]}" "${M[@]}" "${INC[@]}" "$@" "${S[@]}" -o "$W/$nm.$a" 2> "$W/build.$nm.$a.txt" || { note "FAIL build $nm $a: $(flat 300 < "$W/build.$nm.$a.txt")"; return 1; }; }
  bb test_poc "$H/test_poc.c" && t poc "$W/test_poc.$a"
  bb test_dec "$H/test_dec.c" && t dec "$W/test_dec.$a"
  bb test_all -DLZ6HC2_DEBUG "$H/test_all.c" && t all "$W/test_all.$a" 150
  bb fast_rt -DLZ6HC2_DEBUG "$H/fast_rt.c" && t fastrt "$W/fast_rt.$a" 7 300 "${SL[@]}"
  bb craft "$H/craft.c" "$ROOT/bakeoff/hc2vec/jref.c" && t craft "$W/craft.$a"
  bb craft9 "$H/craft9.c" "$ROOT/bakeoff/hc2vec/jref.c" && t craft9 "$W/craft9.$a"
  bb capt "$H/capt.c" "$ROOT/bakeoff/hc2vec/jref.c" && t capt "$W/capt.$a"
  bb diff -DLF_MAIN "$ROOT/bakeoff/fuzz/fz_hc2_diff.c" "$ROOT/bakeoff/hc2vec/jref.c" && t diff "$W/diff.$a" "$N" 17
  bb rt "$H/rt.c" && t rt "$W/rt.$a" 1..15 "${SL[@]}"
  bb hc2fuzz "$H/hc2fuzz.c" "$ROOT/bakeoff/hc2vec/jref.c" && {
    mkdir -p "$W/blk.$a"
    bb mkblk "$H/mkblk.c" && for lv in 1 4 9 13 15; do for f in "${SL[@]}"; do head -c 200000 "$f" > "$W/blk.$a/in"; run "$W/mkblk.$a" $lv "$W/blk.$a/in" "$W/blk.$a/$(basename "$f").L$lv.hc2" || note "FAIL hc2 mkblk L$lv $f"; done; done
    t hc2fuzz "$W/hc2fuzz.$a" "$N" "$W/blk.$a"/*.hc2; }
done
# the frame: hc v2 frames at every level and several block sizes (streaming decode, 4 KB output chunks, block by block), and
# crafted frame errors (FLG bit 1 with BD 6/7, bit 29 without FLG bit 1, bits 29 + 30, damaged hc v2 payloads)
FR=("$ROOT/lib/lz6.c" "$ROOT/lib/lz6hc.c" "$ROOT/lib/lz6frame.c" "$ROOT/lib/xxhash.c" "$ROOT/lib/entropy/lz6fse.c" "$ROOT/lib/entropy/lz6seq.c" "$ROOT/lib/entropy/lz6huf.c")
for a in "${ARCHS[@]}"; do
  M=(); [ "$a" = m32 ] && M=(-m32)
  if $CC "${SAN[@]}" "${M[@]}" -DXXH_NAMESPACE=LZ6_ "${INC[@]}" -I"$ROOT/lib/entropy" "$H/hc2frame.c" "${FR[@]}" "${S[@]}" -o "$W/hc2frame.$a" -lm -lpthread 2> "$W/build.hc2frame.$a.txt"; then
    out=$(run "$W/hc2frame.$a" neg 2>&1); rc=$?
    if [ $rc -eq 0 ]; then note "PASS hc2 frame neg $a: $(echo "$out" | tail -1 | head -c 160)"; else note "FAIL hc2 frame neg $a rc=$rc: $(echo "$out" | grep FAIL | flat 400)"; fi
    out=$(run "$W/hc2frame.$a" rt "$W/xml.s" "$W/mr.s" "$W/samba.s" 2>&1); rc=$?
    if [ $rc -eq 0 ]; then note "PASS hc2 frame rt $a: $(echo "$out" | tail -1 | head -c 160)"; else note "FAIL hc2 frame rt $a rc=$rc: $(echo "$out" | grep FAIL | flat 400)"; fi
  else note "FAIL build hc2frame $a: $(flat 300 < "$W/build.hc2frame.$a.txt")"; fi
done
$CC "${SAN[@]}" "${INC[@]}" "$H/ctxreuse.c" "${S[@]}" -o "$W/ctxreuse" 2> "$W/build.ctxreuse.txt" &&
  { out=$(run "$W/ctxreuse" "$SIL/mozilla" 2>&1); rc=$?; if [ $rc -eq 0 ]; then note "PASS hc2 ctxreuse: $(echo "$out" | tail -1 | head -c 160)"; else note "FAIL hc2 ctxreuse rc=$rc: $(echo "$out" | flat 400)"; fi; } ||
  note "FAIL build ctxreuse: $(flat 300 < "$W/build.ctxreuse.txt")"
if $CC -O1 -g -fsanitize=thread -std=gnu99 "${INC[@]}" "$H/test_mt.c" "${S[@]}" -o "$W/test_mt" -lpthread 2> "$W/build.mt.txt"; then
  out=$(run "$W/test_mt" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS hc2 mt: $(echo "$out" | tail -1)"; else note "FAIL hc2 mt rc=$rc: $(echo "$out" | flat 400)"; fi
else note "FAIL build test_mt: $(flat 300 < "$W/build.mt.txt")"; fi
exit $fail
