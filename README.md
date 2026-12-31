# lz6

**lz6** is a lossless compressor with the ratio of the LZMA family and a much faster decoder. On Silesia, `-14` is 2% smaller than xz -9 at the same decoding speed, and `-13` is within 4% of xz -9 while decoding about 10x faster. It is the successor of LZ4 and [LZ5 v1.5], and its formats are stable since v1.7.0.

| Component | Status |
|---|---|
| CI | [![CI][ciBadge]][ciLink] |
| Latest release | [![Release][relBadge]][relLink] |

Current release: **v2.5.0** ([downloads](https://github.com/YadeWira/lz6/releases): static Linux x86-64, win64 and win32 binaries). What changed: [NEWS](NEWS).

## Usage

```
lz6 -1 file              # compress: about the ratio of LZMA's first level, several times faster
lz6 -13 file             # high compression, fast decoding
lz6 -15 file             # maximum compression (decodes at LZMA speed)
lz6 --hc -9 file         # hc v2: larger files than seq, decoding at 2-3 GB/s
lz6 -d file.lz6          # decompress (any mode; the file says how it was written)
lz6 -1 -B5 -T0 file      # all cores: the same bytes as one thread, several times faster
lz6 -1 -c file | lz6 -d -c
```

`lz6 --help` lists every option; the man page is `programs/lz6.1`.

### Which mode

| Mode | Use it for | Silesia | Decoding |
|---|---|---:|---:|
| `--fast=2`, `--fast=1` | speed over ratio | 2-4 points larger than `-1` | ~1 GB/s |
| `-1` to `-13` (seq) | the general case: ratio of the LZMA family, fast decoding | 27.7% to 23.9% | ~1 GB/s |
| `-14`, `-15` (seq, adaptive blocks) | the smallest files | 22.6%, 22.2% | ~115 MB/s |
| `--hc -1` to `--hc -15` (hc v2) | decoding speed first | 52.2% to 29.5% | 2-3 GB/s |
| `-0` (default), `--hc1` | the classic LZ5-style frame codec | | |

Blocks go up to 256 MB and match windows up to 32 MB. Frames are self-describing and each block decodes on its own.

## Benchmarks

One thread, memory to memory, per file, on one pinned core of a Xeon E5-2697A v4, the machine otherwise idle ([lzbench], best of two passes). Silesia is 12 files (212 MB); AIT is 7 files (11 MB).

| codec | Silesia | enc MB/s | dec MB/s | AIT | dec MB/s |
|---|---:|---:|---:|---:|---:|
| **lz6 -15** | **22.23%** | **0.52** | **110** | **43.30%** | **79** |
| **lz6 -14** | **22.56%** | **1.1** | **116** | **43.50%** | **94** |
| **lz6 -13** | **23.86%** | **1.1** | **1,032** | **44.80%** | **1,092** |
| **lz6 -1** | **27.70%** | **53** | **963** | **46.16%** | **1,087** |
| **lz6 --hc -15** | **29.48%** | **2.7** | **2,158** | **58.68%** | **2,350** |
| **lz6 --hc -1** | **52.16%** | **635** | **2,353** | **76.00%** | **2,930** |
| xz -9 (LZMA2) | 23.02% | 2.6 | 112 | 45.92% | 56 |
| lzma -9 | 23.00% | 2.7 | 86 | 46.00% | 44 |
| fast-lzma2 -10 | 22.97% | 3.9 | 88 | 45.50% | 40 |
| uf-lzma2 -11 | 22.88% | 1.3 | 121 | 44.13% | 54 |
| RAR -m5 | 25.07% | | 159 (process) | 48.62% | 71 (process) |
| zpaq -m5 / zpaqfranz -m5 | 18.45% | | 0.35 | 40.79% | 0.36 |

- **`-14` and `-15`** are smaller than every LZMA-family codec in the table, and decode about as fast as xz on Silesia and faster on AIT. The cost is compression: 0.5-1.1 MB/s, against 2.6 MB/s for xz -9.
- **`-13`** decodes 8-12x faster than the LZMA family on Silesia (19-27x on AIT). It is 3.6% larger than xz -9 on Silesia and smaller than xz on AIT.
- **`-1`** is the same size as `xz -1` (27.70%), with 3x the compression speed and 10x the decoding speed.
- **`--hc`** gives up ratio to decode at 2-3 GB/s, twice the speed of the seq levels.
- **zpaq** is 17-26% smaller on Silesia and about 3,000x slower to decode.

Versions, dates and harness details, every level, and comparisons with zstd, lizard, misa77, lz4 and lz5 are in the wiki's [Benchmarks](https://github.com/YadeWira/lz6/wiki/Benchmarks) page and in [bakeoff/VS_LZMA_ZPAQ.md](bakeoff/VS_LZMA_ZPAQ.md).

## Multithreading

`-T#` sets the worker threads (`0` = one per core, default `1`). **The compressed file is byte for byte what one thread writes**, and any `.lz6` file decodes with any `-T`.

silesia.tar (212 MB), command line, one thread against 16:

| level | size | 1 thread | 16 threads | decode, 1 -> 16 threads |
|---|---:|---:|---:|---:|
| `-14 -B5` | 22.95% | 185.0 s | 26.6 s | 105 -> 559 MB/s |
| `-13 -B5` | 24.61% | 160.5 s | 28.3 s | 662 -> 1,376 MB/s |
| `-1 -B5` | 28.60% | 4.54 s | 1.05 s | 638 -> 1,367 MB/s |
| `--hc -9 -B5` | 33.68% | 6.61 s | 1.31 s | 1,044 -> 1,606 MB/s |
| `--hc -1 -B5` | 52.17% | 0.50 s | 0.28 s | 1,087 -> 1,385 MB/s |

- Each thread works on one block, so more blocks mean a better speed-up. On large inputs the seq levels default to `-B7` (256 MB blocks, for ratio); `-B5` costs 0.6-0.8 points of ratio and scales much better.
- Compression is threaded for the seq levels, `--fast` and `--hc`; `--hc1` and `-0` compress on one thread. Decompression is threaded for every mode.
- Memory grows with `-B` and `-T`. The command line starts fewer threads when they would need more than half the physical memory.
- For callers with their own threads, `lz6frame.h` has a block-level API (`LZ6F_compressBlockIndependent()`, ...).

More rows and thread counts: wiki [Benchmarks](https://github.com/YadeWira/lz6/wiki/Benchmarks).

## Build

Linux (gcc or clang, C99). The same commands should work on macOS, where support is only theoretical:

```
make -C programs lz6
```

Windows (mingw-w64 cross-compile from Linux):

```
./build_windows.sh      # win64 + win32, static, Win7 SP1+, no extra DLL
```

## How it works

lz6 started as a fork of LZ5 v1.5 and grew into a family of codecs that share one frame format:

- **seq engine** (`--fast`, `-1` to `-15`): an LZ match finder feeding an FSE/rANS entropy stage. Levels 14 and 15 write adaptive blocks with a range coder and an LZMA-style optimal parse.
- **Per-data transforms**: byte planes for interleaved samples, regeneration of pseudo-random data from its seed, an x86 CALL/JMP filter on detected code, and several literal codings.
- **Per-block dispatch**: each block of a frame picks its own engine (seq, light LZ or raw), and the compressor cuts blocks where the content changes.
- **hc v2** (`--hc`): a byte-aligned LZ block with split token, side and literal streams, made for decoding speed ([lz6_HC2_format.md](lz6_HC2_format.md)).
- **Classic codec** (`-0`, `--hc1`): the LZ5-style byte-wise matcher, hardened and tuned.

## Compatibility

**Stable since v1.7.0.** The formats are frozen: a file written by v1.6.11-pre or any later version decodes with every later version.

- Newer versions read every older file. Some modes need a newer decoder, and older versions refuse their files with a header error:

  | Files written by | Need at least |
  |---|---|
  | seq levels (format 2) | v2.0.0 |
  | `--hc`, `-14` and `-15` | v2.2.0 |

  v2.3.0 and v2.4.0 changed no format.
- **Not promised:** the exact bytes an encoder writes. Levels are retuned between versions, and 32-bit and 64-bit builds differ for some inputs. Within one build the output does not depend on the thread count.
- The shared library is `liblz6.so.2`. Its API is what `lz6.h`, `lz6hc.h`, `lz6frame.h`, `lz6seq.h` and `lz6hc2.h` declare, except the block of `lz6hc.h` marked internal.

Testing: a safety gate (`bakeoff/seqgate.sh`), libFuzzer harnesses, sanitizers, command-line and install tests, and Windows 7/10 VMs. CI runs on Linux x86-64/arm64 and under ASAN/UBSan. macOS support is theoretical: beyond a CI job, which releases do not wait for, nobody tests it. What is covered and the known limits: wiki [Development](https://github.com/YadeWira/lz6/wiki/Development).

## Documentation

- [NEWS](NEWS): what changed in each release, with measured costs and refuted ideas. Release summaries are on the [wiki home](https://github.com/YadeWira/lz6/wiki/Home).
- Format documents:
  - [lz6_Frame_format.md](lz6_Frame_format.md): the frame;
  - [lz6_Block_format.md](lz6_Block_format.md): the raw block;
  - [lz6_Seq_format.md](lz6_Seq_format.md): the seq stream;
  - [lz6_HC2_format.md](lz6_HC2_format.md): hc v2.
- Test vectors for independent decoders: [bakeoff/seqvec](bakeoff/seqvec/) (seq) and [bakeoff/hc2vec](bakeoff/hc2vec/) (hc v2).
- Comparisons: [bakeoff/VS_LZMA_ZPAQ.md](bakeoff/VS_LZMA_ZPAQ.md) and [bakeoff/COMPETITORS.md](bakeoff/COMPETITORS.md).
- Tests: [bakeoff/fuzz/README.md](bakeoff/fuzz/README.md), plus `bakeoff/seqgate.sh`, `bakeoff/clitest.sh` and `bakeoff/installtest.sh`.
- [Wiki](https://github.com/YadeWira/lz6/wiki): architecture, decoder internals, development workflow and roadmap.

## History

lz6 began as a fork of LZ5 v1.5. At one point the AI agent developing it was set to compete against the agent developing **ozip** (a compressor since discarded); lz6 won. As a trophy it took parts of ozip's entropy backend and built the **seq engine**, which turned out so strong in ratio that it was hard to make fast, and lz6 was left half abandoned.

It was taken up again to compete with the fast compressors, but that fight went to a separate project, **syc** (the **sylz** algorithm). So lz6 changed course: it aims at the heavyweights (the LZMA family, zpaq and RAR) with a decoder far faster than theirs.

## License

The tree carries three licenses, by origin:

| Part | License |
|---|---|
| lz6's own code: `lib/entropy/` (the seq engine), `lib/hc2/` and `lib/lz6hc2.h` (hc v2), `programs/lz6mt.h`, `bakeoff/`, `.github/`, the format documents | [MIT](LICENSE), Copyright (c) 2026 Yade Bravo |
| `lib/` derived from LZ4/LZ5: `lz6.c`, `lz6hc.c`, `lz6frame.c`, `xxhash.c` | BSD 2-Clause, Copyright (c) Yann Collet ([lib/LICENSE](lib/LICENSE)) |
| `programs/` derived from the LZ4/LZ5 command line: `lz6cli.c`, `lz6io.c`, `bench.c`, `datagen*` | GPL v2 or later ([programs/COPYING](programs/COPYING)) |

The library is MIT and BSD (permissive). The `lz6` command-line program links the GPL-derived files, so the binary is GPL v2 or later.

[LZ5 v1.5]: https://github.com/inikep/lz5
[lzbench]: https://github.com/inikep/lzbench
[relBadge]: https://img.shields.io/github/v/release/YadeWira/lz6 "Latest release"
[relLink]: https://github.com/YadeWira/lz6/releases/latest
[ciBadge]: https://github.com/YadeWira/lz6/actions/workflows/ci.yml/badge.svg "Continuous Integration"
[ciLink]: https://github.com/YadeWira/lz6/actions/workflows/ci.yml
