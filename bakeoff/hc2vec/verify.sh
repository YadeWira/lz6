#!/bin/bash
# verify.sh - checks every vector of bakeoff/hc2vec and writes VERIFY.tsv.
#   bash verify.sh [WORK]          (VERIFY_OUT=FILE writes the table there instead of VERIFY.tsv)
# WORK is where mk.sh built the tools (default ${TMPDIR:-/tmp}/lz6-hc2vec; run "BUILD_ONLY=1 bash mk.sh WORK" first).
# Columns of VERIFY.tsv, one per build of the working tree (x64, m32 = i386, a64 = aarch64 under qemu-user):
#   decoding: decchk (LZ6_decompress_hc2_exact, LZ6_decompress_hc2 and the reference decoder jref.c must all
#   produce the original, or all reject an x_ vector); for e_ vectors also "same" when encvec -check finds that
#   this build's encoder writes the stored block byte for byte (the encoder's output must not depend on the platform).
# Also checks the SHA-256 of every file against MANIFEST.tsv. Exit status 1 on any failure.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${1:-${TMPDIR:-/tmp}/lz6-hc2vec}
RUN=${RUN:-taskset -c 0-7}
V=$HERE/vectors; OUT=${VERIFY_OUT:-$HERE/VERIFY.tsv}; bad=0
if [ ! -f "$WORK/a_max_osize.orig" ]; then   # the one original not stored (16 MiB): the assembler writes it again
  mkdir -p "$WORK/regen" && "$WORK/mkvec" "$WORK/regen" > /dev/null && mv "$WORK/regen/a_max_osize.orig" "$WORK/" && rm -rf "$WORK/regen"
fi
sfx() { [ "$1" = x64 ] || printf '_%s' "$1"; }
ARCHS=(x64); [ -x "$WORK/decchk_m32" ] && ARCHS+=(m32); [ -x "$WORK/decchk_a64" ] && ARCHS+=(a64)
# checksums
tail -n +2 "$HERE/MANIFEST.tsv" | while IFS=$'\t' read -r name hb o ob hs os by what; do
  [ "$(sha256sum "$V/$name.hc2" | cut -d' ' -f1)" = "$hs" ] || echo "FAIL checksum $name.hc2"
  [ "$o" = - ] && continue
  f=$V/$o; [ -f "$f" ] || f=$WORK/$o
  [ "$(sha256sum "$f" | cut -d' ' -f1)" = "$os" ] || echo "FAIL checksum $o"
done > "$WORK/sums.txt"
[ -s "$WORK/sums.txt" ] && { cat "$WORK/sums.txt"; bad=1; }
# encoder determinism per build
for a in "${ARCHS[@]}"; do $RUN "$WORK/encvec$(sfx $a)" -check "$V" > "$WORK/enc_$a.txt"; done
one() {   # one vector -> one line
  local name=$1 o=$2 line=$1 a r
  for a in "${ARCHS[@]}"; do
    if [ "$o" = - ]; then r=$($RUN "$WORK/decchk$(sfx $a)" "$V/$name.hc2" -size "$(cat "$V/$name.size")" 2>&1)
    else f=$V/$o; [ -f "$f" ] || f=$WORK/$o; r=$($RUN "$WORK/decchk$(sfx $a)" "$V/$name.hc2" "$f" 2>&1); fi
    case $name in e_*) grep -q "^$name OK" "$WORK/enc_$a.txt" && r="$r, same" || r="FAIL: $r, encoder output differs";; esac
    line="$line"$'\t'"$r"
  done
  printf '%s\n' "$line"
}
(IFS=$'\t'; printf 'name\t%s\n' "${ARCHS[*]}") > "$OUT"
tail -n +2 "$HERE/MANIFEST.tsv" | cut -f1,3 | while IFS=$'\t' read -r name o; do one "$name" "$o"; done > "$WORK/verify.body"
sort "$WORK/verify.body" >> "$OUT"
n=$(($(wc -l < "$OUT") - 1))
f=$(tail -n +2 "$OUT" | grep -c FAIL)
echo "$n vectors verified on ${#ARCHS[@]} builds, $f with a failure"
[ "$f" = 0 ] && [ $bad = 0 ] && { echo "all vectors pass"; exit 0; }
tail -n +2 "$OUT" | grep FAIL | head -20; exit 1
