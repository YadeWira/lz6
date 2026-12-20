# lz6

**lz6** is a lossless compressor: the ratio class of the LZMA family with a decoder an order of magnitude faster. On Silesia, `-13` is within 8% of xz -9 and decodes about 10x faster; on the AIT set it is smaller than xz, lzma and fast-lzma2. It competes with xz / lzma, [fast-lzma2], [uf-lzma2], zpaq and RAR in ratio, and with [zstd], [lizard] and [misa77] in decode speed (see [Benchmarks](#benchmarks)). It is the successor of LZ4 and LZ5 v1.5, and since v1.7.0 its formats are stable (see [Status](#status)).

| Component | Status |
|---|---|
| CI | [![CI][ciBadge]][ciLink] |
| Latest release | [![Release][relBadge]][relLink] |

It started as a fork of [LZ5 v1.5] (itself a LZ4 derivative) and grew into its own codec family:

- **Frame LZ/HC codec** — the classic LZ5-style byte-wise matcher, hardened and tuned (`-0`, and `--hc1` since v2.2.0).
- **hc v2** (`--hc`, v2.2.0) — a byte-aligned LZ block with split token, side and literal streams and two repeat offsets, for decoding speed: levels 1-15, blocks up to 16 MB, compressed on `-T#` threads ([lz6_HC2_format.md](lz6_HC2_format.md), test vectors in [bakeoff/hc2vec](bakeoff/hc2vec/)).
- **seq engine** — an LZ match finder feeding an FSE/rANS entropy stage, with per-data-type transforms (byte-plane for interleaved floats, PRNG regeneration for pseudo-random data, order-0/order-1/huffman literal coding).
- **LZ6S2** — per-block codec dispatch: every block inside one frame picks its own engine (seq / light-LZ / raw escape).
- **LZ6S3** — content segmentation: the compressor tracks the byte-entropy profile while reading and cuts blocks at content shifts, so each region gets its own literal mode and transform.
- **x86 branch filter** — CALL/JMP `rel32` operands are converted to absolute addresses on detected code ranges, only where a trial shows it pays (Silesia `ooffice`, a Windows DLL: 44.4% -> 38.2% at level 15).
- **Multithreaded command line** — `-T#` runs blocks on a worker pool for compression (the seq levels and `--fast`) and decompression (any frame). The output is identical at any thread count (see [Multithreading](#multithreading)).

Current release: **v2.4.0** ([releases](https://github.com/YadeWira/lz6/releases): static Linux x86-64, win64 and win32 binaries).

New in v2.4.0: seq **`-14` is 3.6% smaller** on Silesia (2.1% smaller than xz -9) at the same decoding speed, by trying level 15's LZMA-style parse next to its own coding; it compresses 16% slower on Silesia. **`-15` compresses 2.7 times as fast** with the same output. `--hc -11` to `-14` are 0.2% to 0.9% smaller on Silesia (repetitive text up to 11%) at about the same speed. No format change: 2.4.0, 2.3.0 and 2.2.0 read each other's files. Details in [NEWS](NEWS).

New in v2.3.0: `--hc` is smaller at levels 1-5, 11 and 12 with no format change (Silesia -1.8% and -1.5% at `--hc -11` and `-12`, text -3% to -5%), and its fast levels no longer lose repeats that lie megabytes back in a block (a repeat of random data inside a 16 MiB block costs at most 30 bytes, where 2.2.0 stored up to 12.6 MB). Decoding speed is unchanged; compression takes 6% to 14% longer at those levels, still less than lz5-ex 1.5.6. Every other mode writes the same bytes as v2.2.0, and both versions read each other's files. Details in [NEWS](NEWS).

New in v2.2.0: `--hc` writes **hc v2**, a new block format for decoding speed (smaller than lz5-ex 1.5.6 at every level on Silesia and AIT, and decoded more than twice as fast as seq `-1` on both totals, in memory); the old codec is `--hc1`. Seq levels **`-14` and `-15`** are new: adaptive range-coded blocks, 2.0% and 6.8% smaller than `-13` on Silesia, decoded at LZMA speed (around 90 MB/s). Levels 1-13 are 0.4% to 1.8% smaller on Silesia than in v2.1.0 at the same decoding speed. lz6 2.2 reads every older file; older versions refuse `--hc`, `-14` and `-15` files with a header error. Details in [NEWS](NEWS).

v2.1.0 added `LZ6_compress_seq_opt`, which restricts the block kinds and literal modes the seq encoder writes (for decoders that implement a subset of the format), and a set of 80 test vectors in [bakeoff/seqvec](bakeoff/seqvec/) for independent decoders. No format change, and the same bytes as v2.0.2 by default.

v2.0.2: encoder fixes with no format change (blocks that begin with incompressible data, data after long incompressible runs at `-1` to `-5`, 16-bit samples, UTF-16 text, dropped literal epochs): Silesia 0.3-0.8% smaller than v2.0.1 at every level, and far more on those inputs. v2.0.1 made `-1` compress 3-7% faster than v1.7.1.

v2.0.0 brought **format 2** and a new level ladder. Every level is smaller than the same level of v1.7.1 (Silesia -0.3% to -1.9%, AIT -0.1% to -0.9%) and compresses faster (1% to 51% less time on one thread; -3 27%, -5 48%, -11 51%); decoding takes 7-13% more time. The entropy tables now change along a block (*table epochs*) and their headers are smaller. lz6 2.0 reads every v1.x file; v1.x refuses a 2.0 seq file with a header-version error. Details in [NEWS](NEWS) and [lz6_Seq_format.md](lz6_Seq_format.md).

v1.7.1 was a bug-fix release of the command line (a file compressed onto itself, `-c` with `-m`, a failed last write, `-b`, skippable frames from a pipe, macOS threads), with the MIT licence and CI.

v1.7.0 was the **first stable release**: the formats are frozen (the seq stream is specified in [lz6_Seq_format.md](lz6_Seq_format.md)), and the test campaign before it fixed four bugs of the `-pre` series (blocks over the format limits that did not decode, an encoder output that depended on the address of the input, a 1-byte over-read of the block decoder, several command-line errors) and the library's `make install`. See [NEWS](NEWS); the history of the `-pre` releases is in the [wiki](https://github.com/YadeWira/lz6/wiki/Home).

## Usage

```
lz6 -1 file                    # compress (seq engine: about the ratio of the LZMA family's first level, several times faster)
lz6 -13 file                   # high compression, fast decoding
lz6 -15 file                   # maximum compression (v2.2.0; decodes at LZMA speed)
lz6 --fast file                # the fast tier: speed over ratio (--fast=2 is faster still)
lz6 --hc -9 file         # hc v2 (v2.2.0): larger files than the seq engine, much faster decoding
lz6 --hc1 -9 file        # classic LZ6-HC frame codec (what --hc wrote until v2.1)
lz6 -d file.lz6          # decompress (codec-agnostic, per-block dispatch)
lz6 -1 -c file | lz6 -d -c     # pipes
lz6 -m file1 file2       # multiple inputs
lz6 -1 -B5 -T0 file      # all cores: same bytes as one thread, several times faster
lz6 -d -T4 file.lz6      # decompress on 4 threads (any file, any -T)
```

Levels 1-15 and `--fast[=N]` (the fast tier) select the seq engine (14 and 15 write adaptive blocks, which decode about ten times slower than 1-13); the default level uses the classic fast LZ frame codec. v1.6.12-pre renumbered the seq levels: v1.6.11-pre's `-N` is `-(N-2)` now for N >= 3, and its `-2` and `-1` are `--fast=1` and `--fast=2` (a smaller, slower fast tier, see [NEWS](NEWS)). Blocks up to 256MB, match windows up to 32MB. Frames are self-describing and independently decodable per block. `lz6 --help` lists every option; the man page is `programs/lz6.1`.

## Multithreading

`-T#` sets the worker threads (`0` = one per core, default `1`). Seq blocks are self-contained, so the command line compresses and decodes them on an ordered pool and writes them back in input order: **the compressed file is byte-for-byte what one thread writes**, and any `.lz6` file decodes with any `-T`. There is no format change.

Silesia.tar (212 MB, one file), wall time of the command line, best of 3 (one run for the compression at `-8`, `-13`, `-14` and `--hc -15`), one thread on CPU 0 against 16 threads on CPUs 0-15 (distinct cores of one socket), each run on a quiet machine, v2.2.0 release binary (the `--hc -1` row: v2.3.0, 2026-12-17; the `-14` row: v2.4.0, 2026-12-19). The output of 16 threads is byte-identical to the one of one thread in every row:

| level | size | 1 thread | 16 threads | speed-up | decode, 1 -> 16 threads |
|---|---:|---:|---:|---:|---:|
| `-14 -B5` | 22.95% | 294.1 s | 42.2 s | 7.0x | 99 -> 535 MB/s |
| `-13 -B5` | 24.61% | 160.5 s | 28.3 s | 5.7x | 662 -> 1,376 MB/s |
| `-8 -B5` | 25.09% | 46.3 s | 9.69 s | 4.8x | 648 -> 1,442 MB/s |
| `-3 -B5` | 27.24% | 6.54 s | 1.38 s | 4.7x | 646 -> 1,376 MB/s |
| `-1 -B5` | 28.60% | 4.54 s | 1.05 s | 4.3x | 638 -> 1,367 MB/s |
| `--fast=2 -B5` | 32.69% | 1.99 s | 0.54 s | 3.7x | 614 -> 1,394 MB/s |
| `-3` (default block) | 26.98% | 7.00 s | 2.26 s | 3.1x | 616 -> 1,164 MB/s |
| `-1` (default block) | 27.94% | 4.63 s | 1.47 s | 3.1x | 607 -> 1,146 MB/s |
| `--hc -15 -B5` | 29.69% | 79.2 s | 11.7 s | 6.7x | 1,029 -> 1,413 MB/s |
| `--hc -9 -B5` | 33.68% | 6.61 s | 1.31 s | 5.0x | 1,044 -> 1,606 MB/s |
| `--hc -1 -B5` | 52.17% | 0.50 s | 0.28 s | 1.8x | 1,087 -> 1,385 MB/s |

The decode column is whole-process wall time (read, page faults, checksum), so it is below the in-process library numbers of [Benchmarks](#benchmarks); for `--hc` that fixed cost is most of the time.

Each thread works on one block, so the speed-up is bounded by the number of blocks: on large inputs the seq levels default to `-B7` (blocks up to 256MB, chosen for ratio), and `-B5` or `-B4` make more blocks for 0.6-0.8 points of ratio (`-1`: 27.94% default, 28.60% `-B5`) and a better speed-up (details in the [wiki](https://github.com/YadeWira/lz6/wiki/Benchmarks)).

- Compression is threaded for the seq levels (`-1` to `-15`, `--fast`) and for `--hc` (hc v2 blocks are independent; for both the command line starts fewer threads when they would need more than half the physical memory, 1.5 GB in a 32-bit build); `--hc1` and `-0` compress on one thread (their output depends on the context that compresses a block). Decompression is threaded for every codec.
- Memory grows with `-B` and `-T` (about two blocks per thread, plus the compressor's tables).
- For callers with their own threads, `lz6frame.h` has a block-level API (`LZ6F_compressBlockIndependent()`, `LZ6F_decompressBlockIndependent()`, ...); after `LZ6_seq_init()` the library has no mutable global state.

More numbers (and the other thread counts) are in the wiki's [Benchmarks](https://github.com/YadeWira/lz6/wiki/Benchmarks) page.

## Build

Linux/macOS (gcc or clang, C99):

```
make -C programs lz6
```

The Makefile links pthreads for `-T#`; the Windows build uses Win32 threads and needs no extra DLL.

Windows (mingw-w64 cross-compile from Linux, or MSVC):

```
./build_windows.sh      # win64 + win32, static, Win7 SP1+
```

## Benchmarks

One thread, memory to memory, per file, on 2x Xeon E5-2697A v4 with one core pinned (CPU 44) and the machine otherwise idle (the [lzbench] harness, two passes in opposite order, best of both, 2026-12-16/17, lz6 -14 and -15 2026-12-19 with v2.4.0; zpaq, zpaqfranz and RAR through their command lines, whole process, 2026-10-19). The 12 files of Silesia (212 MB) and the 7 files of AIT A, B, C, E, F, G, H (11 MB; file D, glibc `random()` output that lz6 regenerates from its seed, is left out). The competitors are uf-lzma2 v1.6.3, xz 5.8.3 (liblzma, `xz -9`), LZMA SDK 26.01 (`lzma -9`), fast-lzma2 1.0.1, zpaq 7.15, zpaqfranz and RAR 7.23 (`-m5`, closed source). lz6 is v2.2.0, except the `--hc -1` row: v2.3.0 (2026-12-17, same harness); `--hc` rows are hc v2 in blocks of 16 MiB.

| codec | Silesia | enc MB/s | dec MB/s | AIT (7 files) | dec MB/s |
|---|---:|---:|---:|---:|---:|
| **lz6 -15** | **22.23%** | **0.39** | **113** | **43.30%** | **79** |
| **lz6 -14** | **22.55%** | **0.71** | **120** | **43.48%** | **97** |
| **lz6 -13** | **23.86%** | **1.1** | **1,032** | **44.80%** | **1,092** |
| **lz6 -1** | **27.70%** | **53** | **963** | **46.16%** | **1,087** |
| **lz6 --hc -15** | **29.48%** | **2.7** | **2,158** | **58.68%** | **2,350** |
| **lz6 --hc -1** | **52.16%** | **635** | **2,353** | **76.00%** | **2,930** |
| xz -9 (LZMA2) | 23.02% | 2.6 | 112 | 45.92% | 56 |
| lzma -9 | 23.00% | 2.7 | 86 | 46.00% | 44 |
| fast-lzma2 -10 | 22.97% | 3.9 | 88 | 45.50% | 40 |
| uf-lzma2 -10 | 22.97% | 3.9 | 120 | 45.50% | 55 |
| uf-lzma2 -11 | 22.88% | 1.3 | 121 | 44.13% | 54 |
| RAR -m5 | 25.07% | | 159 (process) | 48.62% | 71 (process) |
| zpaq -m5 / zpaqfranz -m5 | 18.45% | | 0.35 | 40.79% | 0.36 |

lz6 `-15` is the smallest of the table after zpaq on both sets (22.23% against 22.88% for uf-lzma2 -11 and 23.02% for xz -9) and decodes about as fast as xz on Silesia and faster on AIT, but compresses at 0.39 MB/s; `-14` is 2.0% smaller than xz -9 on Silesia (22.55%) and compresses at 0.71 MB/s. lz6 `-13` decodes 8-12x faster than the LZMA family on Silesia (19-27x on AIT) at a size 3.6% larger than xz -9 (23.86% against 23.02%); on AIT it is smaller than xz, lzma, RAR, fast-lzma2 and uf-lzma2 -10 (uf-lzma2 -11 reaches 44.13%). RAR -m5 is 5% larger than `-13` on Silesia and 3.8 points behind on AIT (its decode figure is whole-process wall clock, not comparable with the in-memory ones). zpaq -m5 is 17-26% smaller than the rest on Silesia (6-16% on AIT) and about 3,000x slower to decode. `--hc` gives up ratio for decoding at 2-3 GB/s, twice the speed of the seq levels. Entry level: `-1` (27.70%) against `xz -1` (27.70%, 17 MB/s encode, 97 decode, measured 2026-10-28): the same size, 3x the encode speed and 10x the decode speed.

Through the command line a file is cut into blocks by content (`-B7` for big files), so the size of a big file can differ from the one-block library figure: see the CLI sizes in [Multithreading](#multithreading).

The encode side is the price: `-13` compresses at about 1.1 MB/s (`-1` at 53 MB/s; xz -9 at 2.6). Levels 1-8 compress 2-6% slower than in v2.0.2 and `-13` 26-30% faster, for output 0.1-1.8% smaller (same session, wiki). The tables against zstd, lizard, misa77, lz4 and lz5 (where lz6 decodes 1.1-1.4x faster than zstd at the same ratio from `--fast=1` up), every level, the per-version comparisons and the per-file figures are in the wiki's [Benchmarks](https://github.com/YadeWira/lz6/wiki/Benchmarks) page, [bakeoff/VS_LZMA_ZPAQ.md](bakeoff/VS_LZMA_ZPAQ.md) and [bakeoff/COMPETITORS.md](bakeoff/COMPETITORS.md). Decoding also scales with `-T` (see [Multithreading](#multithreading)).

## Documentation

- [lz6_Block_format.md](lz6_Block_format.md) — raw block format
- [lz6_Frame_format.md](lz6_Frame_format.md) — frame format (block codec flags, per-block dispatch)
- [lz6_Seq_format.md](lz6_Seq_format.md) — the seq stream: one block of the seq engine, every layout, the limits, and what is frozen
- [bakeoff/COMPETITORS.md](bakeoff/COMPETITORS.md) — competitive analysis vs zstd, lizard, misa77
- [bakeoff/VS_LZMA_ZPAQ.md](bakeoff/VS_LZMA_ZPAQ.md) — lz6 against xz, lzma, fast-lzma2, uf-lzma2, zpaq, zpaqfranz and RAR, per file
- [bakeoff/](bakeoff/) — the per-version comparisons (`V16*_VS_*.md`), the benchmark scripts and the test harnesses
- [bakeoff/fuzz/README.md](bakeoff/fuzz/README.md), `bakeoff/seqgate.sh`, `bakeoff/clitest.sh`, `bakeoff/installtest.sh` — the libFuzzer harnesses, the safety gate, the command-line tests and the install test
- [bakeoff/seqvec/](bakeoff/seqvec/) — test vectors for decoders of the seq stream (80 blocks, manifest, a stream inspector and a hand assembler)
- [NEWS](NEWS) — what changed in each release, including measured costs and refuted ideas
- `lib/entropy/lz6seq.h` — the seq codec API
- [Wiki](https://github.com/YadeWira/lz6/wiki) — architecture, seq stream format, decoder internals, development workflow, roadmap

## History

lz6 began as a fork of LZ5 v1.5. At one point the AI agent that was developing it was set to compete against the agent that was developing **ozip** (a compressor since discarded), to see which would win; lz6 won. As a trophy it took parts of ozip's entropy backend and built the **seq engine** (matches found by lz6's own match finder, coded as sequences with FSE/ANS, Huffman and rANS). The engine turned out so strong in ratio that it was hard to make fast, and lz6 was left half abandoned as a curiosity.

It was taken up again to compete with the fast compressors, but that fight went to a separate project, **syc**, which produced the algorithm **sylz** (v2, v3). So lz6 changed course: it stopped chasing the fast compressors and aims at the heavyweights, the LZMA family, zpaq and RAR, with a decoder that is far faster than theirs (see [Benchmarks](#benchmarks)).

## License

lz6 started as a fork of LZ5 v1.5, itself a LZ4 derivative, so the tree carries three licenses, by origin:

| Part | License |
|---|---|
| lz6's own code: `lib/entropy/` (the seq engine), `programs/lz6mt.h`, `bakeoff/`, `.github/`, the format documents | [MIT](LICENSE), Copyright (c) 2026 Yade Bravo |
| `lib/` derived from LZ4/LZ5: `lz6.c`, `lz6hc.c`, `lz6frame.c`, `xxhash.c` | BSD 2-Clause, Copyright (c) Yann Collet ([lib/LICENSE](lib/LICENSE)) |
| `programs/` derived from the LZ4/LZ5 command line: `lz6cli.c`, `lz6io.c`, `bench.c`, `datagen*` | GPL v2 or later ([programs/COPYING](programs/COPYING)) |

The library is MIT and BSD (permissive). The `lz6` command-line program links the GPL-derived files, so the binary is GPL v2 or later.

## Status

**Stable since v1.7.0.** The compressed formats (frame, plain block, seq stream) are frozen: a stream written by v1.6.11-pre or any later version decodes with every later version. v2.0.0 added seq format 2 (written by 2.x, read by 2.x; format 1 stays readable). v2.2.0 adds the hc v2 block (`--hc`, [lz6_HC2_format.md](lz6_HC2_format.md)) in frames marked by FLG bit 1, which 2.1 and older refuse with a header error; `--hc1` writes the classic frames, byte for byte as `--hc` did in 2.1. The shared library's soname is `liblz6.so.2` (`liblz6.so.1` up to v1.7.1); the API is what `lz6.h`, `lz6hc.h`, `lz6frame.h`, `lz6seq.h` and `lz6hc2.h` declare, except the block of `lz6hc.h` marked internal (the seq codec's hooks into the match finder, which change between versions).

**Not promised:** the bytes an encoder writes for the same input (levels are retuned between versions; 32-bit and 64-bit builds differ for some inputs; aarch64 and x86-64 agree). Within one build the output does not depend on the thread count or on where the input sits in memory.

Tested with the safety gate (`bakeoff/seqgate.sh`), libFuzzer harnesses, sanitizer runs, command-line and install tests, a round trip of a 39,778-file corpus, and Windows 7/10 VMs; CI runs on Linux x86-64/arm64, macOS and under ASAN/UBSan. What is covered and the known limits are in the [wiki](https://github.com/YadeWira/lz6/wiki/Development).

[LZ5 v1.5]: https://github.com/inikep/lz5
[zstd]: https://github.com/facebook/zstd
[lizard]: https://github.com/inikep/lizard
[misa77]: https://github.com/welcome-to-the-sunny-side/misa77
[lzbench]: https://github.com/inikep/lzbench
[fast-lzma2]: https://github.com/conor42/fast-lzma2
[uf-lzma2]: https://github.com/YadeWira/ultra-fast-lzma2
[relBadge]: https://img.shields.io/github/v/release/YadeWira/lz6 "Latest release"
[relLink]: https://github.com/YadeWira/lz6/releases/latest
[ciBadge]: https://github.com/YadeWira/lz6/actions/workflows/ci.yml/badge.svg "Continuous Integration"
[ciLink]: https://github.com/YadeWira/lz6/actions/workflows/ci.yml
