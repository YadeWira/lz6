#!/bin/bash
# mk.sh - builds the tools of bakeoff/hc2vec and (re)writes the vectors and MANIFEST.tsv.
#   bash mk.sh [WORK]
# WORK (default ${TMPDIR:-/tmp}/lz6-hc2vec) receives the tools: mkvec (hand assembler), encvec (encoder vectors),
# decchk (library + reference decoder), each also as _m32 and _a64 (aarch64, static, run under qemu-user) when those
# compilers exist. The vectors are written to vectors/ except the 16 MiB original of a_max_osize, which mkvec
# regenerates into WORK (verify.sh does it).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../.." && pwd)
WORK=${1:-${TMPDIR:-/tmp}/lz6-hc2vec}; mkdir -p "$WORK"
L=$ROOT/lib/hc2; LIB=("$L/lz6hc2_dec.c" "$L/lz6hc2_enc.c" "$L/lz6hc2_fast.c" "$L/lz6hc2_dfast.c" "$L/lz6hc2_mid.c" "$L/lz6hc2_opt.c")
CF=(-O2 -std=gnu99 -Wall -Wextra -I"$ROOT/lib")
build() {   # suffix compiler [flags]
    local s=$1 cc=$2; shift 2
    "$cc" "${CF[@]}" "$@" -o "$WORK/mkvec$s" "$HERE/mkvec.c"
    "$cc" "${CF[@]}" "$@" -o "$WORK/encvec$s" "$HERE/encvec.c" "${LIB[@]}"
    "$cc" "${CF[@]}" "$@" -o "$WORK/decchk$s" "$HERE/decchk.c" "$HERE/jref.c" "${LIB[@]}"
}
build "" "${CC:-gcc}"
build _m32 "${CC:-gcc}" -m32 2> /dev/null || echo "no -m32 build"
command -v aarch64-linux-gnu-gcc > /dev/null && build _a64 aarch64-linux-gnu-gcc -static || echo "no aarch64 build"
[ "${BUILD_ONLY:-0}" = 1 ] && exit 0
V=$HERE/vectors; mkdir -p "$V"
rm -f "$V"/*.hc2 "$V"/*.orig "$V"/*.size
"$WORK/mkvec" "$V" > "$WORK/what.a"
"$WORK/encvec" "$V" > "$WORK/what.e"
mv "$V/a_max_osize.orig" "$WORK/a_max_osize.orig"
sha() { sha256sum "$1" | cut -d' ' -f1; }
{
  printf 'name\thc2_bytes\torig\torig_bytes\thc2_sha256\torig_sha256\tmade_by\tcontents\n'
  cat "$WORK/what.a" "$WORK/what.e" | while IFS=$'\t' read -r name what; do
    b=$V/$name.hc2
    case $name in
      x_*) o=-; ob="n=$(cat "$V/$name.size")"; os=-; by=assembler ;;
      e_*) base=${name%_L*}; o=$base.orig; ob=$(stat -c %s "$V/$o"); os=$(sha "$V/$o"); by=encoder ;;
      a_max_osize) o=$name.orig; ob=16777216; os=$(sha "$WORK/$o"); by=assembler ;;
      *) o=$name.orig; ob=$(stat -c %s "$V/$o"); os=$(sha "$V/$o"); by=assembler ;;
    esac
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$(stat -c %s "$b")" "$o" "$ob" "$(sha "$b")" "$os" "$by" "$what"
  done
} > "$HERE/MANIFEST.tsv"
echo "$(($(wc -l < "$HERE/MANIFEST.tsv") - 1)) vectors in $V ($(du -sh "$V" | cut -f1))"
