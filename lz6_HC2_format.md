# hc v2 block format

This is the byte layout of one **hc v2 block**, the byte-aligned LZ format that `lz6 --hc` writes since lz6 2.2.0
(`LZ6_compress_hc2` / `LZ6_decompress_hc2`, `lib/lz6hc2.h`). It is complete enough to write an independent decoder.
The reference decoder is `lib/hc2/lz6hc2_dec.c`; the token table it uses is generated from `lib/hc2/lz6hc2_kinds.h`
into `lib/hc2/lz6hc2_tab.h` (`make -C lib tab`). How the lz6 frame carries these blocks is in section 9 and in
[lz6_Frame_format.md](lz6_Frame_format.md). The classic hc v1 block (`--hc1`, `LZ6_decompress_safe`) is
[lz6_Block_format.md](lz6_Block_format.md); the seq block is [lz6_Seq_format.md](lz6_Seq_format.md).

Test vectors (hand-assembled blocks, encoder output of every level, blocks a decoder must reject):
[bakeoff/hc2vec](bakeoff/hc2vec/README.md).

## Stability

This is version 1 of the format, frozen in lz6 2.2.0: every block lz6 2.2.0 writes decodes with every later
version. What the encoder writes for the same input is not part of the promise across versions (levels may be
retuned), but within a version it is the same on every platform (x86-64, i386, aarch64; checked by the vectors).

## 1. Conventions and scope

- A block decodes to exactly `n` bytes. The container gives `n` and the compressed size `cn`. Blocks are
  independent: no dictionary and no history from earlier blocks.
- All multi-byte integers are **little-endian**.
- `varint` is unsigned LEB128: 7 bits per byte, least significant group first, bit 7 = "more bytes follow". At most
  5 bytes; the value must be < 2^32 (in a 5th byte, bits 4..6 must be 0, and its bit 7 must be 0). Non-minimal
  encodings (for example `0x85 0x00` for 5) are valid. A decoder must reject a varint that is truncated, longer
  than 5 bytes, or >= 2^32.
- Limits: **`n <= 2^24` (16 MiB, `LZ6HC2_MAXBLOCK`)**. A decoder must reject a block whose `n` (or osize, or the
  RAW payload size `cn - 1`) is larger, even if it is otherwise well formed (the varint could express sizes up
  to 2^32 - 1). Match offsets are
  1 .. 2^24 - 1. A literal or match length is at most its base + the last code + 255 + 2^24 - 1, so a run longer
  than about 16 MiB could not be encoded anyway: the reference encoder accepts blocks of at most 16 MiB and uses at most 16 MiB of history. Containers split
  larger inputs into blocks of at most 16 MiB (section 9).

## 2. Block layout

```
byte 0: block type
  0 = RAW: bytes 1 .. cn-1 are the output. Valid only if cn == n + 1.
  1 = LZ : the layout below.
  any other value: invalid (reserved).

LZ block:
  type      1 byte  = 1
  osize     varint  must equal n
  segments  repeated until their lengths add up to osize (none if osize == 0), then the block must end exactly.

segment:
  h         varint  kind = h & 1, len = h >> 1; len must be >= 1 and <= (osize - output so far)
  kind 1 (STORED): len bytes, copied to the output.
  kind 0 (LZ):
    nseq    varint  number of sequences (= number of token bytes)
    slen    varint  length of the side stream
    llen    varint  length of the literal stream
    tokens  nseq bytes
    side    slen bytes
    literals llen bytes
    The segment decodes to exactly len bytes (section 6).
```

Validity of the framing: every field lies inside `[src, src + cn)`, the segment lengths add up to osize, and the
last segment ends exactly at `src + cn`. Trailing bytes are invalid.

## 3. Output window

Matches copy from the block's output: a match at output position `pos` (counted from the start of the **block**, not
of the segment) with offset `off` copies from `pos - off`. It may reach into earlier segments of either kind,
never before the block start (`off <= pos`).

## 4. Tokens

Each sequence is one token byte. A token selects a **kind** (rep0, rep1, o8, o16, o24), a literal-length code `a`
(0 .. nll-1) and a match-length code `b` (0 .. nml-1). Codes are assigned kind after kind, in table order:
`token = base(kind) + a * nml(kind) + b`. All 256 values are used.

| kind | tokens   | base | nll | nml | ll base (llb) | min match (mm) | offset bytes in side |
|------|----------|------|-----|-----|---------------|----------------|----------------------|
| rep0 | 0..63    | 0    | 4   | 16  | 1             | 3              | 0                    |
| rep1 | 64..95   | 64   | 4   | 8   | 0             | 3              | 0                    |
| o8   | 96..127  | 96   | 4   | 8   | 0             | 3              | 1                    |
| o16  | 128..191 | 128  | 4   | 16  | 0             | 4              | 2                    |
| o24  | 192..255 | 192  | 4   | 16  | 0             | 5              | 3                    |

- literal length `ll = llb + a`; if `a == nll - 1` (the last code) it is **extended**: `ll = llb + a + ext`.
- match length `ml = mm + b`; if `b == nml - 1` it is extended: `ml = mm + b + ext`.

Examples: token 0 = rep0, ll 1, ml 3. Token 15 = rep0, ll 1, ml 18 + ext. Token 120 = o8 with a = 3, b = 0:
ll 3 + ext, ml 3. rep0 covers ll 1..3 and 4+ext; o16 covers ll 0..2 and 3+ext, ml 4..18 and 19+ext.

`llb` and `mm` only define what the codes mean. A decoder does not check that an encoder would have chosen the kind:
an o16 token with an offset below 256, or an o24 token with an offset below 65536, is valid.

## 5. Side stream and extensions

For each sequence, in token order, the side stream of its segment holds:

1. the offset, if the kind has offset bytes (1, 2 or 3 bytes, little-endian);
2. the literal-length extension, if `a` is the last code;
3. the match-length extension, if `b` is the last code.

An extension is one byte `x`: if `x < 255`, `ext = x`; if `x == 255`, three more bytes follow and
`ext = 255 + u24le` (at most 255 + 2^24 - 1).

## 6. Decoding

The decoder keeps two repeat offsets, `rep0` and `rep1`, both **1** at the start of the block. They carry over from
one LZ segment to the next; stored segments do not change them.

For each LZ segment covering output `[start, start + len)`:

```
pos = start
repeat nseq times:
  t = next token -> kind, a, b
  if kind is o8/o16/o24: off = next osz side bytes (LE); rep1 = rep0; rep0 = off
  if kind is rep1:       off = rep1; rep1 = rep0; rep0 = off          (swap)
  if kind is rep0:       off = rep0                                   (reps unchanged)
  ll = llb + a (+ ext from side if a is the last code)
  copy ll bytes from the literal stream to output[pos..]; pos += ll
  ml = mm + b (+ ext from side if b is the last code)
  copy ml bytes from output[pos - off ..] to output[pos ..], byte by byte (off < ml repeats the pattern); pos += ml
after nseq sequences: the remaining literal bytes ("trailing literals") are copied; then pos must equal start + len
```

Order within a sequence: the offset bytes are read before the extensions; the literal-length extension before the
match-length extension; the reps are updated before the match is copied (so the match uses `off`).

Note: rep0 has llb = 1, so a rep0 sequence always has at least one literal. (A rep0 match right after a match would
only extend that match.)

## 7. Validity rules

A decoder must reject the block (and may have written anything inside `[dst, dst + n)`) if any of these holds:

- type byte not 0 or 1; RAW with `cn != n + 1`; `cn == 0`; `n > 2^24` (section 1);
- a malformed varint (section 1); `osize != n`;
- a segment with len 0, or longer than what remains of osize; a stored segment longer than the remaining input;
- an LZ segment whose `nseq + slen + llen` exceeds the remaining input;
- inside an LZ segment: the side stream runs out while reading an offset or an extension; a literal copy needs more
  literal bytes than remain or would pass the segment end; `off == 0` or `off > pos` (block position) at a match; a
  match would pass the segment end; after the last token, the side stream is not consumed exactly; the trailing
  literals do not fill the segment exactly;
- the segments do not cover osize, or bytes remain after the last segment.

A conforming decoder never reads outside `[src, src + cn)` and never writes outside `[dst, dst + n)`, for any input.
The reference decoder also never forms a pointer outside them (its write prefetch address is computed as an integer).

## 8. Encoder conventions (not format rules)

- Kind choice: rep0 if `off == rep0` and `ll >= 1`, else rep1 if `off == rep1`, else o8 below 256, o16 below 65536,
  o24 otherwise.
- The reference encoder never ends a literal run less than 16 bytes before the block end (its literal copies are
  16 bytes wide). The decoder does not rely on it.
- **Stored sub-blocks.** The encoder evaluates the block in sub-blocks of about `2^sblog` bytes (a sub-block ends
  at the first sequence end past that length). A sub-block is stored when its LZ bytes (tokens + side + literals)
  are not smaller than its length, or when LZ saves no more than `len * rawrel / 256 + nseq * rawseq / 16` bytes.
  A stored sub-block restores the reps of its start, as the decoder will. Adjacent sub-blocks of the same kind are
  merged into one segment, so a block with no stored sub-block has exactly one LZ segment. The level table sets
  `sblog, rawrel, rawseq` per level; in lz6 2.2.0 and 2.3.0:

  | levels | sblog | rawrel | rawseq | effect |
  |---|---|---|---|---|
  | 1-3, 9-15 | 17 (128 KiB) | 0 | 0 | stored only where LZ does not shrink the sub-block |
  | 4 | 12 (4 KiB) | 0 | 12 | also stored where LZ saves at most 12/16 byte per sequence |
  | 5 | 17 | 0 | 15 | at most 15/16 byte per sequence |
  | 6-8 | 15 (32 KiB) | 0 | 16 | at most 1 byte per sequence |

  The rawseq rule stores data such as AIT file A (4-byte o16 matches that save about one byte each) for decode
  speed. These are encoder choices: the decoder does not depend on them, and a retuned level table changes them.
- The whole block is written as RAW (type 0) when every segment is stored or the LZ block would not be smaller
  than `n + 1`.
- Worst case: `cn <= n + 16` (`LZ6_compressBound_hc2`).

## 9. The lz6 frame

An hc v2 block travels in an ordinary lz6 frame (magic `0x184D2206`, [lz6_Frame_format.md](lz6_Frame_format.md))
with two marks:

1. **FLG bit 1** (reserved, and required to be 0, until lz6 2.2.0) = "this frame may contain hc v2 blocks". Every
   older lz6 decoder (1.6.x to 2.1.x) refuses such a frame in the header with `ERROR_reservedFlag_set`, before it
   reads a block. The version field keeps its meaning (`01` for the frames `lz6 --hc` writes). Bit 0 stays reserved.
2. **Block header bit 29** = "this block is hc v2":

   | bits 31 / 30 / 29 | block | size field |
   |---|---|---|
   | 1 / x / x | stored (raw bytes) | bits 30-0 |
   | 0 / 1 / 0 | seq block | bits 29-0 |
   | 0 / 0 / 1 | **hc v2 block** (this document) | **bits 28-0** |
   | 0 / 0 / 0 | hc v1 (LZ/HC) block | bits 29-0 |
   | 0 / 1 / 1 | invalid | |

   A block with bit 29 is valid only in a frame with FLG bit 1. The per-block mark lets the stateless per-block
   decoder `LZ6F_decompressBlockIndependent(dst, cap, payload, blockHeaderWord)` (used by the multithreaded command
   line) decode it without the frame header; its caller checks FLG bit 1 (`frameInfo.blockCodec ==
   LZ6F_blockCodec_hc2`).

**Block size.** A frame with FLG bit 1 must have independent blocks and a Block Maximum Size of at most 16 MB
(BD 1-5): a decoder rejects other values with `ERROR_maxBlockSize_invalid`. A writer asked for 64 or 256 MB writes
16 MB blocks.

**Decoded size.** The frame records only the block maximum; the block carries its own decoded size (osize, or
`cn - 1` for RAW). The frame decodes it with `LZ6_decompress_hc2(src, dst, cSize, maxBlockSize)`, which reads the
size from the block header, rejects it if it is above the capacity or 16 MiB, and decodes exactly that many bytes.

**Incompressible blocks.** The frame writer gives the encoder a capacity of `n - 1`: a block that does not shrink
is written as a stored frame block (bit 31), never as an hc v2 RAW block, so `LZ6F_compressBound` is unchanged.
