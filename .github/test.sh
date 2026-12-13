#!/bin/bash
# CI test: build the command line, round-trip generated inputs at every level, run the command-line checks.
#   .github/test.sh [path of the lz6 binary]   (default: programs/lz6, built by `make -C programs lz6`)
# The inputs are generated here (no corpus is needed); bakeoff/clitest.sh gets stand-ins for the three Silesia files it reads.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; CLI="${1:-$ROOT/programs/lz6}"; CLI="$(cd "$(dirname "$CLI")" && pwd)/$(basename "$CLI")"
W="$(mktemp -d "${TMPDIR:-/tmp}/lz6ci.XXXXXX")"; trap 'rm -rf "$W"' EXIT
[ -x "$CLI" ] || { echo "no binary at $CLI"; exit 2; }
fail=0; bad() { echo "FAIL $1"; fail=1; }

# inputs: text (the sources), binary (the executable), structured 16-bit samples, zeros, noise, a repeat that crosses the 64 KB window
mkdir -p "$W/in"
cat "$ROOT"/lib/*.c "$ROOT"/lib/entropy/*.c "$ROOT"/programs/*.c > "$W/in/text"
cp "$CLI" "$W/in/binary"
python3 - "$W/in" <<'PY'
import sys, random, struct
d = sys.argv[1]; r = random.Random(1)
open(d + "/samples", "wb").write(b"".join(struct.pack("<h", int(2000 * ((i % 97) - 48) / 48) + r.randint(-9, 9)) for i in range(400000)))
open(d + "/zeros", "wb").write(bytes(3000000))
open(d + "/noise", "wb").write(bytes(r.getrandbits(8) for _ in range(1500000)))
blk = bytes(r.getrandbits(8) for _ in range(70000))
open(d + "/repeat", "wb").write(blk * 20)
open(d + "/one", "wb").write(b"x")
open(d + "/empty", "wb").write(b"")
PY

n=0
for f in "$W"/in/*; do
  for o in -0 --fast=2 --fast=1 -1 -3 -5 -8 -13 -14 -15 "--hc1 -9" "--hc -1" "--hc -4" "--hc -9" "--hc -13" "--hc -15" "--hc -9 -T4" "--hc -1 -B7" "--hc -6 -B3 -T3" "-1 -B3" "-1 -T4" "-3 -T0 -B4" "-14 -B4 -T3"; do
    "$CLI" $o -c "$f" > "$W/c.lz6" 2> "$W/err" || { bad "compress $(basename "$f") $o: $(head -c 200 "$W/err")"; continue; }
    "$CLI" -d -c "$W/c.lz6" 2> "$W/err" | cmp -s - "$f" || { bad "round trip $(basename "$f") $o"; continue; }
    "$CLI" -d -T3 -c "$W/c.lz6" 2> "$W/err" | cmp -s - "$f" || { bad "round trip -T3 $(basename "$f") $o"; continue; }
    "$CLI" -t "$W/c.lz6" > /dev/null 2>&1 || bad "-t $(basename "$f") $o"
    n=$((n+1))
  done
done
echo "round trips: $n"

# the library compresses a block that begins with incompressible bytes (until v2.0.1 its first 32 KB decided for the whole block when
# the caller gave room for a stored block; the command line gives less room and was not affected, so this goes through -b)
head -c 100000 "$W/in/noise" > "$W/noisetext"; cat "$W/in/text" >> "$W/noisetext"
ts=$(wc -c < "$W/in/text")
for o in -1 -8 --fast=2; do
  bs=$("$CLI" -b -i1 $o "$W/noisetext" 2>&1 | tr '\r' '\n' | grep -a -E ' -> +[0-9]+ \(' | tail -1 | sed -E 's/.*-> *([0-9]+) .*/\1/')
  [ -n "$bs" ] && [ "$bs" -lt $((100000 + ts / 2)) ] || bad "noise then text -b $o: $bs bytes of $((100000 + ts))"
  "$CLI" $o -c "$W/noisetext" | "$CLI" -d -c | cmp -s - "$W/noisetext" || bad "round trip noise then text $o"
done
# encoder choices that used to depend on where the data sat in the block (v2.0.2); sizes through -b (one block, the library's room)
bsize() { "$CLI" -b -i1 $1 "$2" 2>&1 | tr '\r' '\n' | grep -a -E ' -> +[0-9]+ \(' | tail -1 | sed -E 's/.*-> *([0-9]+) .*/\1/'; }
python3 - "$W" <<'PY'
import sys, random
w = sys.argv[1]; r = random.Random(7)
t = open(w + "/in/text", "rb").read(); n = open(w + "/in/noise", "rb").read(); b = open(w + "/in/binary", "rb").read()
nib = lambda k: bytes(r.getrandbits(4) for _ in range(k))
big = bytes(r.getrandbits(8) for _ in range(3000000)) + n[::-1] + n[1::2] + n[::3]   # 5.75 MB without repeats
open(w + "/u16", "wb").write(t[:len(t) & ~1].decode("latin-1").encode("utf-16-le"))   # UTF-16 text (one lane is all zeros), length % 4 == 0
open(w + "/nibnoisenib", "wb").write(nib(65536) + n + nib(500000))       # mostly literals, of two kinds
open(w + "/textnoise2", "wb").write(t[:65536] + n + n)                   # high entropy everywhere but the start, and a repeat
open(w + "/tn", "wb").write(t[:65536] + big)                             # a long incompressible run...
open(w + "/tnb", "wb").write(t[:65536] + big + b)                        # ...and the same followed by a binary
PY
a=$(bsize -8 "$W/u16"); b=$(bsize -8 "$W/in/text")
[ -n "$a" ] && [ -n "$b" ] && [ "$a" -le $((b + b / 5)) ] || bad "UTF-16 text at -8: $a bytes against $b for the same text in 8 bits"
a=$(bsize -2 "$W/nibnoisenib"); b=$(bsize -1 "$W/nibnoisenib")
[ -n "$a" ] && [ -n "$b" ] && [ "$a" -le $((b + b / 50)) ] || bad "noise between 4-bit symbols: $a bytes at -2, $b at -1 (literal epochs dropped)"
a=$(bsize -1 "$W/textnoise2"); b=$(wc -c < "$W/textnoise2")
[ -n "$a" ] && [ "$a" -le $((b * 3 / 4)) ] || bad "text, then noise twice: $a bytes of $b (the repeat was not found: block stored?)"
a=$(bsize -3 "$W/tnb"); b=$(bsize -3 "$W/tn"); c=$(bsize -3 "$W/in/binary")
[ -n "$a" ] && [ -n "$b" ] && [ -n "$c" ] && [ $((a - b)) -le $((c + c / 25)) ] || bad "a binary after 5.75 MB of noise at -3: $((a - b)) bytes against $c alone"
for f in u16 nibnoisenib textnoise2 tnb; do for o in -1 -5 -8; do
  "$CLI" $o -c "$W/$f" | "$CLI" -d -c | cmp -s - "$W/$f" || bad "round trip $f $o"
done; done
# the seq test vectors (bakeoff/seqvec) decode with this tree, and LZ6_compress_seq_opt keeps to its masks
LIBSRC="$ROOT/lib/lz6.c $ROOT/lib/lz6hc.c $ROOT/lib/lz6frame.c $ROOT/lib/xxhash.c $ROOT/lib/entropy/lz6fse.c $ROOT/lib/entropy/lz6huf.c $ROOT/lib/entropy/lz6seq.c"
LIBSRC="$LIBSRC $ROOT/lib/hc2/lz6hc2_dec.c $ROOT/lib/hc2/lz6hc2_enc.c $ROOT/lib/hc2/lz6hc2_fast.c $ROOT/lib/hc2/lz6hc2_dfast.c $ROOT/lib/hc2/lz6hc2_mid.c $ROOT/lib/hc2/lz6hc2_opt.c"
SV="$ROOT/bakeoff/seqvec"
if ${CC:-cc} -O1 -I"$ROOT/lib" -I"$ROOT/lib/entropy" -o "$W/decchk" "$SV/decchk.c" $LIBSRC -lm 2> "$W/err" &&
   ${CC:-cc} -O1 -I"$ROOT/lib" -I"$ROOT/lib/entropy" -o "$W/encvec" "$SV/encvec.c" $LIBSRC -lm 2>> "$W/err" &&
   ${CC:-cc} -O1 -o "$W/inspect" "$SV/inspect.c" 2>> "$W/err"; then
  nv=0
  for s in "$SV"/vectors/*.seq; do
    o="${s%.seq}.orig"; [ -f "$o" ] || continue
    "$W/decchk" "$s" "$o" > /dev/null 2>&1 || bad "vector $(basename "$s") does not decode to its original"
    "$W/inspect" -s "$s" > /dev/null 2>&1 || bad "vector $(basename "$s"): the inspector cannot walk it"
    nv=$((nv+1))
  done
  [ "$nv" -ge 91 ] || bad "only $nv seq vectors found"
  # the bytes of every vector are those of the manifest (a checkout that normalises line ends corrupts them)
  tail -n +2 "$SV/MANIFEST.tsv" | while IFS=$'\t' read -r name sb ob ssha osha rest; do
    [ "$(sha256sum < "$SV/vectors/$name.seq" | cut -c1-64)" = "$ssha" ] || echo "FAIL vector $name.seq differs from its manifest checksum"
    [ ! -f "$SV/vectors/$name.orig" ] || [ "$(sha256sum < "$SV/vectors/$name.orig" | cut -c1-64)" = "$osha" ] || echo "FAIL vector $name.orig differs from its manifest checksum"
  done > "$W/vsum"
  [ -s "$W/vsum" ] && { cat "$W/vsum"; fail=1; }
  echo "seq vectors: $nv"
  for f in text binary samples noise; do for lv in 1 5 9; do
    "$W/encvec" "$W/in/$f" 0 0 $lv 0x0 0x0 "$W/m.seq" "$W/m.orig" > /dev/null 2>&1 || { bad "encvec $f -$lv, no masks"; continue; }
    "$W/inspect" -s "$W/m.seq" | grep -q -E 'x86|plane|prng|m[135678]' && bad "$f -$lv with empty masks: $("$W/inspect" -s "$W/m.seq" | cut -c1-120)"
    "$W/encvec" "$W/in/$f" 0 0 $lv 0x0F 0x20 "$W/m.seq" "$W/m.orig" > /dev/null 2>&1 || { bad "encvec $f -$lv, mode 5 only"; continue; }
    "$W/inspect" -s "$W/m.seq" | grep -q -E 'm[13678]' && bad "$f -$lv with literal mode 5 only: $("$W/inspect" -s "$W/m.seq" | cut -c1-120)"
  done; done
else
  bad "the seq vector tools do not compile: $(head -c 300 "$W/err")"
fi
# levels 14-15 (adaptive blocks, v2.2.0): frame version '11' (2.0 and 2.1 refuse the frame), '10' below; smaller than -13 on text
for lv in 13 14 15; do
  "$CLI" -$lv -c "$W/in/text" > "$W/a$lv.lz6"
  v=$(( $(od -An -tu1 -j4 -N1 "$W/a$lv.lz6") >> 6 ))
  [ $lv -ge 14 ] && [ $v -ne 3 ] && bad "-$lv writes frame version $v, not 3"
  [ $lv -lt 14 ] && [ $v -ne 2 ] && bad "-$lv writes frame version $v, not 2"
done
[ "$(wc -c < "$W/a14.lz6")" -lt "$(wc -c < "$W/a13.lz6")" ] || bad "-14 is not smaller than -13 on text"
[ "$(wc -c < "$W/a15.lz6")" -le "$(wc -c < "$W/a14.lz6")" ] || bad "-15 is larger than -14 on text"
"$CLI" -14 -B3 -c "$W/in/text" > "$W/r1.lz6"; "$CLI" -14 -B3 -T4 -c "$W/in/text" > "$W/r4.lz6"
cmp -s "$W/r1.lz6" "$W/r4.lz6" || bad "-14 -T4 writes other bytes than one thread"
# the output does not depend on the thread count
"$CLI" -1 -B3 -c "$W/in/text" > "$W/t1.lz6"; "$CLI" -1 -B3 -T4 -c "$W/in/text" > "$W/t4.lz6"
cmp -s "$W/t1.lz6" "$W/t4.lz6" || bad "-T4 writes other bytes than one thread"

# hc v2 (--hc, v2.2.0): FLG bit 1 marks its frames (and only them), blocks of at most 16 MB (BD <= 5), the same bytes at any
# thread count; --hc1 writes the classic hc frames (FLG bit 1 clear) and every level of both decodes
flg() { od -An -tu1 -j4 -N1 "$1" | tr -d ' '; }
bd() { echo $(( ($(od -An -tu1 -j5 -N1 "$1") >> 4) & 7 )); }
for o in "--hc -1" "--hc -9 -B7" "--hc -15"; do
  "$CLI" $o -c "$W/in/text" > "$W/h.lz6"; f=$(flg "$W/h.lz6")
  [ $(( f & 2 )) = 2 ] || bad "$o: FLG $f without bit 1"
  [ "$(bd "$W/h.lz6")" -le 5 ] || bad "$o: block size code $(bd "$W/h.lz6") above 5"
done
for o in -0 -1 -14 "--hc1 -9"; do "$CLI" $o -c "$W/in/text" > "$W/h.lz6"; f=$(flg "$W/h.lz6"); [ $(( f & 2 )) = 0 ] || bad "$o: FLG $f has bit 1"; done
"$CLI" --hc -9 -B3 -c "$W/in/text" > "$W/h1.lz6"; "$CLI" --hc -9 -B3 -T4 -c "$W/in/text" > "$W/h4.lz6"
cmp -s "$W/h1.lz6" "$W/h4.lz6" || bad "--hc -T4 writes other bytes than one thread"
prev=0; for lv in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
  "$CLI" --hc -$lv -c "$W/in/text" > "$W/h.lz6" || { bad "--hc -$lv compress"; continue; }
  "$CLI" -d -c "$W/h.lz6" | cmp -s - "$W/in/text" || bad "--hc -$lv round trip"
  "$CLI" --hc1 -$lv -c "$W/in/binary" | "$CLI" -d -c | cmp -s - "$W/in/binary" || bad "--hc1 -$lv round trip"
  s=$(wc -c < "$W/h.lz6"); [ $prev = 0 ] || [ "$s" -le "$prev" ] || bad "--hc -$lv ($s bytes) larger than -$((lv-1)) ($prev) on text"; prev=$s
done
# the hc v2 test vectors (bakeoff/hc2vec): every decoder agrees, the encoder writes the stored blocks byte for byte
HV="$ROOT/bakeoff/hc2vec"
if BUILD_ONLY=1 bash "$HV/mk.sh" "$W/hv" > "$W/err" 2>&1; then
  RUN= VERIFY_OUT="$W/hv/VERIFY.tsv" bash "$HV/verify.sh" "$W/hv" > "$W/hvout" 2>&1 || bad "hc2 vectors: $(tail -5 "$W/hvout" | tr '\n' ' ' | head -c 400)"
  echo "hc2 vectors: $(head -1 "$W/hvout")"
else
  bad "the hc2 vector tools do not compile: $(head -c 300 "$W/err")"
fi
# the token table of hc v2 is the one its generator writes; the shared library exports only the public hc v2 names (ELF)
make -s -C "$ROOT/lib" tabcheck > "$W/err" 2>&1 || bad "$(cat "$W/err")"
if [ "$(uname)" = Linux ]; then make -s -C "$ROOT/lib" symcheck > "$W/err" 2>&1 || bad "$(tail -3 "$W/err")"; fi

# -c with several files: every frame goes to stdout, one after the other, and they decode as one stream
"$CLI" -1 -c -m "$W/in/text" "$W/in/binary" "$W/in/empty" | "$CLI" -dc | cmp -s - <(cat "$W/in/text" "$W/in/binary" "$W/in/empty") || bad "-c -m to stdout"
"$CLI" -1 -c -m "$W/in/text" "$W/in/binary" > "$W/m.lz6"; "$CLI" -dc -m "$W/m.lz6" "$W/m.lz6" | cmp -s - <(cat "$W/in/text" "$W/in/binary" "$W/in/text" "$W/in/binary") || bad "-dc -m to stdout"

# the output may not be the input (it would be emptied before it is read), nor a link to it
cp "$W/in/text" "$W/same"; cp "$W/in/text" "$W/same.0"; ln "$W/same" "$W/same.hard" 2>/dev/null
"$CLI" -1 -f -q "$W/same" "$W/same" 2>/dev/null && bad "compress over its own input"
"$CLI" -1 -f -q "$W/same" "$W/same.hard" 2>/dev/null && [ -e "$W/same.hard" ] && bad "compress over a link to its input"
cmp -s "$W/same" "$W/same.0" || bad "input changed after the refused overwrite"

# a write that fails at the very end (the last bytes sit in the stdio buffer until the close) is an error too
if [ -w /dev/full ]; then
  "$CLI" -1 -q -c "$W/in/one" > /dev/full 2>/dev/null && bad "compress to a full disk reported success"
  "$CLI" -1 -q "$W/in/one" "$W/full.lz6"; "$CLI" -d -q -c "$W/full.lz6" > /dev/full 2>/dev/null && bad "decode to a full disk reported success"
  "$CLI" -d -f -q "$W/full.lz6" /dev/full 2>/dev/null && bad "decode into /dev/full reported success"
fi

# -b measures what the levels compress with: its sizes match the command line's (they were the classic codec's, 52.8% at -1)
head -c 400000 "$W/in/text" > "$W/bm.in"
for lv in -1 -5 --fast=2; do
  bsz=$("$CLI" -b -i1 $lv "$W/bm.in" 2>&1 | tr '\r' '\n' | grep -a -E ' -> +[0-9]+ \(' | tail -1 | sed -E 's/.*-> *([0-9]+) .*/\1/')
  csz=$("$CLI" $lv -c "$W/bm.in" | wc -c)
  [ -n "$bsz" ] && [ "$(( csz - bsz ))" -ge 0 ] && [ "$(( csz - bsz ))" -le 64 ] || bad "-b $lv size $bsz against the command line's $csz"
done
"$CLI" -b -i1 2>/dev/null && bad "-b without a file name reported success"

# skippable frames in the stream: from a file, and from a pipe (which cannot seek: the bytes are read and dropped)
python3 - "$W/skip.lz6" "$W/in/text" "$CLI" <<'P'
import sys,struct,subprocess
out,src,cli=sys.argv[1:4]
fr=subprocess.run([cli,'-1','-q','-c',src],capture_output=True,check=True).stdout
sk=lambda n,sz: struct.pack('<II',0x184D2A50+n,sz)+bytes(range(256))*(sz//256)+bytes(sz%256)
open(out,'wb').write(sk(0,100000)+fr+sk(7,0)+fr+sk(3,10)+fr+sk(15,70000))
P
cat "$W/in/text" "$W/in/text" "$W/in/text" > "$W/skip.exp"
for T in 1 4; do
  "$CLI" -d -q -T$T -c "$W/skip.lz6" | cmp -s - "$W/skip.exp" || bad "skippable frames from a file -T$T"
  cat "$W/skip.lz6" | "$CLI" -d -q -T$T | cmp -s - "$W/skip.exp" || bad "skippable frames from a pipe -T$T"
done

# the command-line checks: stand-ins for the Silesia files xml, mr and x-ray
mkdir -p "$W/sil"; cp "$W/in/text" "$W/sil/xml"; cp "$W/in/binary" "$W/sil/mr"
cat "$W/in/samples" "$W/in/samples" "$W/in/samples" "$W/in/samples" > "$W/sil/x-ray"
[ "$(uname)" = Linux ] && ldd "$CLI" > /dev/null 2>&1 && export CLI_DYN="$CLI"   # read-error injection needs a dynamic build
SILESIA="$W/sil" CLITEST_WORK="$W/clitest" bash "$ROOT/bakeoff/clitest.sh" "$CLI" | tail -40 ; [ "${PIPESTATUS[0]}" = 0 ] || bad "clitest"

[ $fail -eq 0 ] && echo "PASS" || { echo "FAILED"; exit 1; }
