# hc2vec: test vectors for decoders of the hc v2 block format

110 hc v2 blocks, for anyone who writes a decoder of [lz6_HC2_format.md](../../lz6_HC2_format.md) without the library,
and the cross-platform check of the encoder. Each vector is one block as `LZ6_decompress_hc2` takes it (no frame around it):

- `vectors/NAME.hc2` is the block.
- A valid block has an original, `vectors/ORIG` (the `orig` column of the manifest): the bytes it must decode to.
- A block a decoder must reject has `vectors/NAME.size` instead: the decoded size `n` to try it with, in decimal.
- `MANIFEST.tsv` has one line per vector: name, sizes, SHA-256 of the block and of the original, how it was made and
  what it contains.
- `VERIFY.tsv` is the result of the last verification (see below).

The whole directory is about 6 MB.

## The three kinds of vectors

| prefix | count | made by |
|---|---:|---|
| `a_` | 16 | `mkvec.c`, a hand assembler that shares no code with the library: RAW and empty blocks, every kind, every one of the 256 tokens, 1- and 4-byte length extensions, overlapping matches, offsets equal to the position, the initial reps, o16 and o24 tokens with small offsets, stored and LZ segments with reps carried across them, offsets up to 290,000, non-minimal varints, and a block of the maximum size (2^24 bytes) |
| `x_` | 19 | `mkvec.c`: blocks a decoder must reject (type 2, RAW size, osize and `n`, trailing bytes, segment lengths, varints of 6 bytes or >= 2^32, osize over 2^24, offsets of 0 or past the block start, a match past the segment end, a side stream not consumed, a bad nseq, truncation) |
| `e_` | 75 | the encoder (`LZ6_compress_hc2`, `encvec.c`) at levels 1-15 on five inputs that `encvec.c` generates (text, records, far repeats, random data, random then text): `e_INPUT_LNN.hc2`, original `e_INPUT.orig` |

`a_max_osize` decodes to 16 MiB; its original is not stored: `mk.sh` and `verify.sh` have the assembler write it
again into their work directory.

## Verifying

```sh
BUILD_ONLY=1 bash mk.sh /tmp/hv     # the tools: x86-64, and -m32 and aarch64 (static, run by qemu-user) when the compilers exist
bash verify.sh /tmp/hv              # writes VERIFY.tsv; exit status 1 on any failure
```

For every vector and every build, `decchk` decodes with `LZ6_decompress_hc2_exact`, with `LZ6_decompress_hc2`
(exact capacity) and with the reference decoder `jref.c` (written from the format document only, byte by byte, every
check explicit): all three must produce the original, or all must reject an `x_` vector. For the `e_` vectors,
`encvec -check` compresses the inputs again with that build and must find the stored block byte for byte: the
encoder's output does not depend on the platform (x86-64, i386 and aarch64 agree). `verify.sh` also checks every file
against its SHA-256 in the manifest (a checkout that rewrites line ends would corrupt them; see `.gitattributes`).

`.github/test.sh` runs both steps on every CI platform.

## Rebuilding

`bash mk.sh [WORK]` builds the tools and writes `vectors/` and `MANIFEST.tsv` again. The `e_` blocks change only
when an encoder level changes; then the new blocks must decode with every earlier decoder (the format does not change).
