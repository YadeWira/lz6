#!/usr/bin/env bash
# seqgate.sh - standing safety gate for the seq decoder (lib/entropy/lz6seq.c, lz6huf.c).
# Usage:  bakeoff/seqgate.sh [REFTREE]
#
# Builds from the repo this script lives in and decodes with an exact-size
# SOURCE and an exact-size DESTINATION, so ASAN sees any read past the end
# of the stream and any write past the end of the output (the CLI and a
# larger malloc hide both). Every check runs on both decoder clones: the
# default build (the BMI2 body on a CPU that has BMI2) and the plain body
# (-DLZ6SEQ_NO_DYNAMIC_BMI2). Per clone, under ASAN+UBSan:
#   pocs     hufpoc + scpoc, the two memory-safety bugs fixed by S0; both must run clean
#   edge     synthetic round trips (sizes 0..300 and 1000..1000000, runs, repeats, random) at 7 levels
#   tinyrt   round trips of tiny blocks (8..707 bytes) at levels -2 -1 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15
#   xfuzz2   mutation fuzz (flips, truncation, random runs, header bytes) on real slices and on small
#            synthetic streams, decoding from an exact-size copy of the mutant
#   xdiff    only with REFTREE (a checkout of the reference decoder): the return value and an output hash of
#            every mutant must equal the reference's. For decoder-only changes. For a backward-compatible format extension
#            (XDIFF_EXT=1) a mutant the reference rejects may be accepted, but one the reference decodes must come out identical
#            (except a mutant whose flags have bit 6 set, which v2.2.0 gave a meaning: the new decoder may reject it).
#   rpzero   two hand-built blocks with an explicit offset equal to rep0: the rep history rule (always push) is pinned
#   planemerge  the SSE2 byte-plane merge against a scalar reference, every plane size 0..300 and random larger ones,
#            exact-size heap buffers (once more with SSE2 compiled out)
#   guard    the level guard of the encoder (seq_guard): skewed 21-symbol data, rows 4-15 (levels 2-13) must round trip and come out at
#            most 2% larger than level 1 (they were up to 7% larger before the guard)
#   planedelta  byte-plane blocks with lanes coded as byte deltas (smooth 16- and 32-bit data, levels 2 3 6 13): round trips with deltas off,
#            as the encoder chooses and forced on every lane (LZ6_PLANEDELTA_FORCE), the delta bit on every forced lane, a size win, and 32000 mutants
#   hufdiff  Huffman literal blocks (valid, and mutated header/stream/truncation) decoded from exact-size buffers: valid
#            blocks must round trip; with REFTREE the return code and output hash of every case must equal the reference's
# Then once: lowaddr (the output must not depend on the address of the source buffer), limits (the block format's limits on a literal run, a match and the sequence count: the rewriting of the parse on small blocks with the limits
# shrunk at build time, and seqbig: real-size blocks that did not decode), prngtab (the table of first glibc random() draws the encoder scans, against the generator for all 65536 seeds), blockdec (the plain block decoder, LZ6_decompress_safe and _partial, on the empty input, every 1- and 2-byte input and
# mutants of valid blocks of levels 0-15, from exact-size buffers; ASAN+UBSan), asan (round trips of 6 files x 7 levels + 25000 fuzz iterations, default build) and m32
# (32-bit build with sanitizers, falling back to none when the toolchain has no 32-bit sanitizer runtime).
# Last, hc2: the hc v2 checks of bakeoff/hc2/hc2gate.sh (lib/hc2, lz6 --hc): crafted blocks and PoCs, a differential fuzz and
# a mutation fuzz against the independent reference decoder bakeoff/hc2vec/jref.c, random-parameter round trips, all 15
# levels on the Silesia slices, context reuse, and test_mt under ThreadSanitizer; 64-bit and -m32, ASAN+UBSan.
# Prints one PASS/FAIL line per check and a final "GATE PASS" or "GATE FAIL"; the exit status is 0 on a pass.
#
# Environment:
#   GATE_N        mutation-fuzz and xdiff iterations per clone (default 60000, about 10 minutes in all;
#                 the gate for a finished change uses GATE_N=300000 TINY_N=5000)
#   TINY_N        tinyrt iterations (default 1000)
#   HUF_N         hufdiff cases per clone (default 20000)
#   BLOCK_N       blockdec mutants (default 100000)
#   HC2_N         hc2 mutants and differential-fuzz iterations (default GATE_N / 4)
#   XDIFF_EXT     1: xdiff accepts mutants that only the new decoder decodes (a format extension that keeps every old stream valid)
#   SILESIA       directory with the Silesia files xml mr ooffice samba x-ray dickens
#   SEQGATE_CPU   CPU number to pin every run to with taskset (default: not pinned)
#   SEQGATE_WORK  scratch directory (default: a mktemp directory, removed after a pass)
#   CC            C compiler (default gcc)
# Sanity: a tree without the S0 fixes FAILs pocs on purpose.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GATE="$ROOT/bakeoff/gate"
REF="${1:-}"
N="${GATE_N:-60000}"
TN="${TINY_N:-1000}"
HN="${HUF_N:-20000}"
BN="${BLOCK_N:-100000}"
SIL="${SILESIA:-/mnt/IA_LAB/agentes/lz6/silesia}"
CC="${CC:-gcc}"

for f in xml mr ooffice samba x-ray dickens; do
  [ -f "$SIL/$f" ] || { echo "GATE FAIL (missing $SIL/$f; set SILESIA)"; exit 2; }
done
[ -z "$REF" ] || [ -f "$REF/lib/entropy/lz6seq.c" ] || { echo "GATE FAIL (REFTREE $REF is not an lz6 checkout)"; exit 2; }
KEEP="${SEQGATE_WORK:-}"
W="${KEEP:-$(mktemp -d "${TMPDIR:-/tmp}/seqgate.XXXXXX")}"
mkdir -p "$W/set" "$W/asan" "$W/m32" || exit 2

run() { if [ -n "${SEQGATE_CPU:-}" ]; then taskset -c "$SEQGATE_CPU" "$@"; else "$@"; fi; }
srcs() { echo "$1/lib/lz6.c $1/lib/lz6hc.c $1/lib/entropy/lz6seq.c $1/lib/entropy/lz6fse.c $1/lib/entropy/lz6huf.c"; }
fail=0
note() { echo "$1"; case "$1" in FAIL*) fail=1 ;; esac; }
flat() { tr '\n' ' ' | head -c "$1"; }

SAN=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -std=gnu11)
INC=(-I"$ROOT" -I"$ROOT/lib" -I"$ROOT/lib/entropy")
S=($(srcs "$ROOT"))

$CC -O2 -std=gnu11 "${INC[@]}" "$GATE/mkseq.c" "${S[@]}" -o "$W/mkseq" -lm || { echo "GATE FAIL (build mkseq)"; exit 8; }
$CC -O2 -std=gnu11 "${INC[@]}" "$GATE/mkset.c" "${S[@]}" -o "$W/mkset" -lm || { echo "GATE FAIL (build mkset)"; exit 8; }

# fuzz corpus: slices of real files at five levels (-2 1 6 13 14; 14 writes adaptive blocks), plus small synthetic streams
for f in xml mr ooffice samba x-ray; do head -c 300000 "$SIL/$f" > "$W/$f.s"; done
head -c 200000 "$SIL/dickens" > "$W/dickens.s"
for L in -2 1 6 13 14; do for f in "$W"/*.s; do run "$W/mkseq" $L "$f" "$W/set/$(basename "$f").L$L.seq"; done; done
"$W/mkset" "$W/set" > /dev/null

grep -qw bmi2 /proc/cpuinfo 2>/dev/null || note "FAIL bmi2: this CPU has no BMI2, the BMI2 clone is not exercised"

for clone in bmi2 default; do
  X=(); [ "$clone" = default ] && X=(-DLZ6SEQ_NO_DYNAMIC_BMI2)
  for poc in hufpoc scpoc; do
    $CC "${SAN[@]}" "${X[@]}" "${INC[@]}" "$GATE/$poc.c" "${S[@]}" -o "$W/${poc}_$clone" -lm || { note "FAIL build $poc $clone"; continue; }
    out=$(run "$W/${poc}_$clone" 2>&1); rc=$?
    if [ $rc -eq 0 ]; then note "PASS $poc $clone"; else note "FAIL $poc $clone rc=$rc: $(echo "$out" | flat 300)"; fi
  done
  $CC "${SAN[@]}" "${X[@]}" "${INC[@]}" "$GATE/edge.c" "${S[@]}" -o "$W/edge_$clone" -lm || { note "FAIL build edge $clone"; continue; }
  out=$(run "$W/edge_$clone" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS edge $clone: $(echo "$out" | tail -1 | head -c 150)"; else note "FAIL edge $clone rc=$rc: $(echo "$out" | flat 400)"; fi
  $CC "${SAN[@]}" "${X[@]}" "${INC[@]}" "$GATE/tinyrt.c" "${S[@]}" -o "$W/tinyrt_$clone" -lm || { note "FAIL build tinyrt $clone"; continue; }
  out=$(run "$W/tinyrt_$clone" "$TN" "$SIL/xml" "$SIL/dickens" "$SIL/mr" "$SIL/ooffice" "$SIL/samba" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS tinyrt $clone ($TN): $(echo "$out" | tail -1)"; else note "FAIL tinyrt $clone rc=$rc: $(echo "$out" | flat 400)"; fi
  $CC "${SAN[@]}" "${X[@]}" "${INC[@]}" "$GATE/xfuzz2.c" "${S[@]}" -o "$W/xfuzz2_$clone" -lm || { note "FAIL build xfuzz2 $clone"; continue; }
  out=$(run "$W/xfuzz2_$clone" "$N" "$W"/set/*.seq 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS xfuzz2 $clone ($N): $(echo "$out" | tail -1)"; else note "FAIL xfuzz2 $clone rc=$rc: $(echo "$out" | flat 500)"; fi
  for t in rpzero planemerge guard planedelta; do
    T=(); [ "$t" = planedelta ] && T=(-DLZ6_TUNING)   # planedelta drives the encoder through LZ6_NO_PLANEDELTA / LZ6_PLANEDELTA_FORCE
    $CC "${SAN[@]}" "${X[@]}" "${T[@]}" "${INC[@]}" "$GATE/$t.c" "${S[@]}" -o "$W/${t}_$clone" -lm || { note "FAIL build $t $clone"; continue; }
    out=$(run "$W/${t}_$clone" 2>&1); rc=$?
    if [ $rc -eq 0 ]; then note "PASS $t $clone: $(echo "$out" | tail -1 | head -c 120)"; else note "FAIL $t $clone rc=$rc: $(echo "$out" | flat 300)"; fi
  done
  $CC "${SAN[@]}" "${X[@]}" "${INC[@]}" "$GATE/hufdiff.c" "$ROOT/lib/entropy/lz6huf.c" -o "$W/hufdiff_$clone" -lm || { note "FAIL build hufdiff $clone"; continue; }
  run "$W/hufdiff_$clone" "$HN" > "$W/hd_new_$clone.out" 2> "$W/hd_new_$clone.err"; rc=$?
  if [ $rc -eq 0 ]; then note "PASS hufdiff $clone ($HN): $(tail -1 "$W/hd_new_$clone.err")"; else note "FAIL hufdiff $clone rc=$rc: $(flat 300 < "$W/hd_new_$clone.err")"; fi
  if [ -n "$REF" ] && $CC -O2 -std=gnu11 "${X[@]}" -I"$REF" -I"$REF/lib" -I"$REF/lib/entropy" "$GATE/hufdiff.c" "$REF/lib/entropy/lz6huf.c" -o "$W/hufdiff_ref_$clone" -lm; then
    run "$W/hufdiff_ref_$clone" "$HN" > "$W/hd_ref_$clone.out" 2> /dev/null
    if cmp -s "$W/hd_new_$clone.out" "$W/hd_ref_$clone.out"; then note "PASS hufdiff-ref $clone: $HN cases identical to REFTREE (rc + output hash)"
    else note "FAIL hufdiff-ref $clone: differs from REFTREE: $(cmp "$W/hd_new_$clone.out" "$W/hd_ref_$clone.out" 2>&1 | head -1)"; fi
  fi
  if [ -n "$REF" ]; then
    RINC=(-I"$REF" -I"$REF/lib" -I"$REF/lib/entropy"); RS=($(srcs "$REF"))
    if $CC -O2 -std=gnu11 "${X[@]}" "${INC[@]}" "$GATE/xdiff.c" "${S[@]}" -o "$W/xdiff_new_$clone" -lm &&
       $CC -O2 -std=gnu11 "${X[@]}" "${RINC[@]}" "$GATE/xdiff.c" "${RS[@]}" -o "$W/xdiff_ref_$clone" -lm; then
      run "$W/xdiff_new_$clone" "$N" "$W"/set/*.seq > "$W/xd_new_$clone.out" 2> /dev/null
      run "$W/xdiff_ref_$clone" "$N" "$W"/set/*.seq > "$W/xd_ref_$clone.out" 2> /dev/null
      if cmp -s "$W/xd_new_$clone.out" "$W/xd_ref_$clone.out" && [ -s "$W/xd_new_$clone.out" ]; then
        note "PASS xdiff $clone: $(wc -l < "$W/xd_new_$clone.out") mutants identical to REFTREE (rc + output hash)"
      elif [ -n "$XDIFF_EXT" ] && [ -s "$W/xd_new_$clone.out" ] && paste -d'|' "$W/xd_new_$clone.out" "$W/xd_ref_$clone.out" |
           awk -F'|' '{ split($1, a, " "); split($2, r, " "); if ($1 != $2) { if (r[2] == 0) ext++; else if (a[2] == 0 && a[4] == 6) b6++; else bad++ } } END { print ext + 0, bad + 0, b6 + 0 > "/dev/stderr"; exit bad > 0 }' 2> "$W/xd_ext_$clone.txt"; then
        note "PASS xdiff $clone (extension): $(wc -l < "$W/xd_new_$clone.out") mutants, every one the reference decodes is identical, $(cut -d' ' -f1 "$W/xd_ext_$clone.txt") more accepted only by the new decoder, $(cut -d' ' -f3 "$W/xd_ext_$clone.txt") with flags bit 6 (ignored before v2.2.0) rejected by it"
      else
        note "FAIL xdiff $clone: differs from REFTREE: $(cmp "$W/xd_new_$clone.out" "$W/xd_ref_$clone.out" 2>&1 | head -1)"
      fi
    else
      note "FAIL build xdiff $clone"
    fi
  fi
done

# the plain block decoder on hostile input (exact-size input and output buffers)
if $CC "${SAN[@]}" "${INC[@]}" "$GATE/blockdec.c" "${S[@]}" -o "$W/blockdec" -lm; then
  out=$(run "$W/blockdec" "$BN" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS blockdec ($BN): $(echo "$out" | tail -1)"; else note "FAIL blockdec rc=$rc: $(echo "$out" | flat 400)"; fi
else
  note "FAIL build blockdec"
fi

# the output must not depend on where the source buffer sits in memory (a pointer below the window wrapped when the buffer was under 2^windowLog):
# 20 MB compressed at 0x800000 and in malloc'd memory, seq and HC levels. No sanitizers (they claim low addresses).
if $CC -O2 -std=gnu11 "${INC[@]}" "$GATE/lowaddr.c" "${S[@]}" -o "$W/lowaddr" -lm; then
  out=$(run "$W/lowaddr" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS lowaddr: $(echo "$out" | tail -1)"; else note "FAIL lowaddr rc=$rc: $(echo "$out" | grep FAIL | head -3 | flat 300)"; fi
else
  note "FAIL build lowaddr"
fi

# the encoder's table of first random() draws against the generator, for every seed (needs the test hook compiled in)
if $CC "${SAN[@]}" -DLZ6SEQ_TEST_HOOKS -D_DEFAULT_SOURCE "${INC[@]}" "$GATE/prngtab.c" "${S[@]}" -o "$W/prngtab" -lm; then
  out=$(run "$W/prngtab" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS prngtab: $(echo "$out" | tail -1)"; else note "FAIL prngtab rc=$rc: $(echo "$out" | flat 300)"; fi
else
  note "FAIL build prngtab"
fi

# the limits of the block format (a literal run or a match over 2^24, more than 2^24 sequences): the rewriting of the parse on small blocks with the
# limits shrunk at build time (edge cases and round trips of the slices), and the real-size blocks that used to give streams that did not decode
LIM=(-DLZ6SEQ_LIMIT_LL=600 -DLZ6SEQ_LIMIT_ML=300 -DLZ6SEQ_LIMIT_SC=20000)
if $CC "${SAN[@]}" "${LIM[@]}" "${INC[@]}" "$GATE/edge.c" "${S[@]}" -o "$W/edge_lim" -lm &&
   $CC "${SAN[@]}" "${LIM[@]}" "${INC[@]}" "$GATE/rt.c" "${S[@]}" -o "$W/rt_lim" -lm; then
  out=$(run "$W/edge_lim" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS limits edge (600/300/20000): $(echo "$out" | tail -1 | head -c 120)"; else note "FAIL limits edge rc=$rc: $(echo "$out" | flat 300)"; fi
  bad=0
  for L in -2 -1 1 3 5 8 13; do for f in "$W"/asan/*.s400k "$W"/asan/dickens.s "$W"/asan/samba.s; do
    [ -f "$f" ] || continue
    out=$(run "$W/rt_lim" $L "$f" 2>&1); rc=$?
    if [ $rc -ne 0 ]; then bad=1; note "FAIL limits rt L$L $f rc=$rc: $(echo "$out" | flat 300)"; fi
  done; done
  [ $bad -eq 0 ] && note "PASS limits rt (600/300/20000): 7 levels x the slices"
else
  note "FAIL build limits"
fi
if $CC "${SAN[@]}" "${INC[@]}" "$GATE/seqbig.c" "${S[@]}" -o "$W/seqbig" -lm; then
  out=$(run "$W/seqbig" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS seqbig: $(echo "$out" | tail -1)"; else note "FAIL seqbig rc=$rc: $(echo "$out" | grep -E 'FAIL|ERROR|runtime' | head -3 | flat 400)"; fi
else
  note "FAIL build seqbig"
fi

# the scalar plane merge (what a build without SSE2 runs)
if $CC "${SAN[@]}" -U__SSE2__ -DLZ6SEQ_NO_DYNAMIC_BMI2 "${INC[@]}" "$GATE/planemerge.c" "${S[@]}" -o "$W/planemerge_scalar" -lm 2> /dev/null; then
  out=$(run "$W/planemerge_scalar" 2>&1); rc=$?
  if [ $rc -eq 0 ]; then note "PASS planemerge scalar: $(echo "$out" | tail -1 | head -c 120)"; else note "FAIL planemerge scalar rc=$rc: $(echo "$out" | flat 300)"; fi
else
  note "FAIL build planemerge scalar"
fi

# round trips at the CLI-free level, ASAN+UBSan, default build; and the 32-bit build on the same slices
for f in xml mr ooffice; do head -c 400000 "$SIL/$f" > "$W/asan/$f.s400k"; done
for f in dickens samba x-ray; do head -c 1500000 "$SIL/$f" > "$W/asan/$f.s"; done
SLICES=("$W"/asan/*.s400k "$W"/asan/dickens.s "$W"/asan/samba.s "$W"/asan/x-ray.s)
if $CC "${SAN[@]}" "${INC[@]}" "$GATE/rt.c" "${S[@]}" -o "$W/rt" -lm &&
   $CC "${SAN[@]}" "${INC[@]}" "$GATE/xfuzz.c" "${S[@]}" -o "$W/xfuzz" -lm; then
  bad=0
  for L in -2 -1 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do for f in "${SLICES[@]}"; do
    out=$(run "$W/rt" $L "$f" 2>&1); rc=$?
    if [ $rc -ne 0 ]; then bad=1; note "FAIL asan rt L$L $f rc=$rc: $(echo "$out" | flat 300)"; fi
  done; done
  for L in -2 1 6 13 14; do for f in "$W"/asan/xml.s400k "$W"/asan/mr.s400k "$W"/asan/ooffice.s400k "$W"/asan/samba.s; do
    run "$W/mkseq" $L "$f" "$W/asan/$(basename "$f").L$L.seq"
  done; done
  out=$(run "$W/xfuzz" 25000 "$W"/asan/*.seq 2>&1); rc=$?
  if [ $rc -ne 0 ]; then bad=1; note "FAIL asan xfuzz rc=$rc: $(echo "$out" | flat 400)"; fi
  [ $bad -eq 0 ] && note "PASS asan: $((17 * ${#SLICES[@]})) round trips and $(echo "$out" | tail -1)"
else
  note "FAIL build asan"
fi

M32=(-O1 -g -m32 -std=gnu11); M32S=""
if $CC "${M32[@]}" -fsanitize=address,undefined "$GATE/hufpoc.c" "${INC[@]}" "${S[@]}" -o "$W/m32/probe" -lm 2> /dev/null; then
  M32+=(-fsanitize=address,undefined -fno-sanitize-recover=undefined); M32S=" +asan+ubsan"
fi
if $CC "${M32[@]}" "${INC[@]}" "$GATE/rt.c" "${S[@]}" -o "$W/m32/rt" -lm &&
   $CC "${M32[@]}" "${INC[@]}" "$GATE/edge.c" "${S[@]}" -o "$W/m32/edge" -lm; then
  bad=0
  for L in -2 1 6 13 14 15; do for f in "${SLICES[@]}"; do
    out=$(run "$W/m32/rt" $L "$f" 2>&1); rc=$?
    if [ $rc -ne 0 ]; then bad=1; note "FAIL m32 rt L$L $f rc=$rc: $(echo "$out" | flat 300)"; fi
  done; done
  out=$(run "$W/m32/edge" 2>&1); rc=$?
  if [ $rc -ne 0 ]; then bad=1; note "FAIL m32 edge rc=$rc: $(echo "$out" | flat 400)"; fi
  [ $bad -eq 0 ] && note "PASS m32$M32S: 24 round trips; $(echo "$out" | tail -1)"
else
  note "FAIL build m32 (no 32-bit toolchain?)"
fi

# hc v2
out=$(HC2_N="${HC2_N:-$((N / 4))}" SILESIA="$SIL" CC="$CC" bash "$ROOT/bakeoff/hc2/hc2gate.sh" "$W/hc2" 2>&1); rc=$?
echo "$out"
case "$out" in *FAIL*) fail=1 ;; esac
[ $rc -eq 0 ] || { [ $fail -eq 1 ] || note "FAIL hc2gate rc=$rc"; fail=1; }

if [ $fail -eq 0 ]; then
  echo "GATE PASS"
  [ -n "$KEEP" ] || rm -rf "$W"
  exit 0
fi
echo "GATE FAIL (scratch kept in $W)"
exit 1
