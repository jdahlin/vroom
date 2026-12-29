# x86-64 tuning: what the CPUs reward and where v++ stands

Measured 2026-12-27 on a Ryzen 7 9700X (Zen 5, Linux), core cycles from `perf_event_open`, the
least of 60 runs over 2048 elements in the L1 cache.  clang 23.1.6, gcc 15.2.0, all at `-O2`.  Small kernels,
not programs: they show which transformation is missing, not how much a program gains.

## Choices per CPU

`include/arch/x64/tuning.h` has a row of properties per CPU: `-mtune=CPU`, else `-march=CPU`, else
`generic`.  A pass reads a property, never a CPU's name.  A CPU gets a row when somebody has timed
it; until then it is `generic`, also when it is the next Zen.

| Property | generic | znver5 | Measured on Zen 5 |
|---|---|---|---|
| `sum_accumulators` | 2 | 4 | a sum of 2048 ints: 0.50 cycles an int in one register, 0.26 in two, 0.17-0.19 in four |
| `fence_by_lock` | yes | yes | `mfence` 82 cycles, `lock orl $0, -64(%rsp)` 20 |
| `scan_waits_for_destination` | no | yes | `tzcnt`, `bsf`, `blsr` into one register: 1 cycle, 0.38 behind an `xor` |
| `loop_vector_bytes` | 32 | 64 | `y[i] += a * x[i]` over 2 KB of floats, TSC cycles for 16 bytes: 0.78 at 128 bits, 0.39 at 256, 0.24 at 512 |

Looked at and left out: a `mov` fuses with the operation right behind it on Zen 5 (AMD's guide 58455,
2.9.4), and the two-address pass already puts it there (GCC's torture tests at `-O2`: 5122 pairs,
53 taken apart).  clang's fused multiply-add in a float dot product costs 4.02 cycles an element
where the multiplication and the addition cost 2.02: the chain then waits for the whole operation.

## Loops on ymm and zmm registers

The vectorizer (`vir/pass/vectorize.cpp`) does a loop of 32- or 64-bit lanes on `loop_vector_bytes`
where the target has them (AVX2, AVX-512BW), `-mprefer-vector-width=` says otherwise.  It thinks in lanes;
`arch/x64/vir/wide-lanes.cpp` names the instruction of each operation, and an operation without one makes it
try half the width.  Two registers a trip; `vectorize-rest` does the remainder on half as wide ones.

TSC cycles for 16 bytes, 2 KB of data, `-march=znver5`:

| Loop | v++ 128 | v++ 256 | v++ 512 | clang 512 |
|---|---|---|---|---|
| `y[i] += a * x[i]`, float | 0.78 | 0.39 | 0.24 | 0.23 |
| `d[i] = a[i] + b[i]`, int | 0.78 | 0.41 | 0.23 | 0.22 |
| `d[i] = a[i] / b[i]`, double | 2.87 | 1.41 | 0.71 | 0.71 |
| sum of ints | 0.37 | 0.18 | 0.11 | |
| largest int | 0.40 | 0.21 | 0.16 | |

At 64 bytes the wide loops are no faster, and integer ones up to a quarter slower: 1.87 and 2.15 cycles for
the addition, 1.07 in clang's.

llvm-test-suite's single-source programs (73 of them, `-march=znver5`): 3.5 % fewer cycles than at 128 bits,
8 % fewer instructions; `dt.c` 4 times as fast.

LINPACK (`linpack-pc.c`, single precision) ran no faster at 512 bits than at 128 with one register a trip
and the remainder at 128 bits; two a trip and the remainder at 256 took 6 % off.

Longs: TSC cycles an element, 512 of them, before (scalar) and after, and clang:

| Loop | before | `x86-64-v2` | clang | `x86-64-v3` | clang | `znver5` | clang |
|---|---|---|---|---|---|---|---|
| `a[i] >> 7` | 0.72 | 0.37 | 0.38 | 0.19 | 0.18 | 0.10 | 0.09 |
| `a[i] << 7` | 0.72 | 0.24 | 0.27 | 0.12 | 0.13 | 0.10 | 0.09 |
| `a[i] < b[i] ? a[i] : 5` | 1.10 | 0.81 | 0.46 | 0.27 | 0.21 | 0.13 | 0.11 |
| the same, unsigned | 1.12 | 0.97 | 0.74 | 0.37 | 0.22 | 0.14 | 0.11 |
| the largest | 2.06 | 1.06 | 0.65 | 0.52 | 0.18 | 0.09 | 0.04 |

Plain x86-64 shifts longs on lanes and compares them one at a time: `pcmpgtq` is SSE4.2's.  clang builds the
order from 32-bit comparisons there.

Still at 128 bits: 8- and 16-bit lanes, loops with carries, gathers, strides or widened sums, and sums of
floats.

## The kernels

Cycles an element, `-march=x86-64` in the first three columns, `-march=znver5` in the last three; the
greatest distance to the better of clang and gcc first.

| Kernel | v++ | clang | gcc | v++ | clang | gcc |
|---|---|---|---|---|---|---|
| `max_red` | 5.02 | 0.76 | 3.02 | 5.02 | 0.06 | 0.14 |
| `popcnt_loop` | 4.01 | 4.16 | 4.04 | 5.01 | 0.12 | 2.08 |
| `sad_u8` | 2.02 | 0.28 | 0.13 | 2.02 | 0.09 | 0.05 |
| `xor_red` | 1.02 | 0.25 | 1.02 | 1.02 | 0.06 | 0.14 |
| `or_red` | 1.02 | 0.24 | 1.02 | 1.02 | 0.06 | 0.13 |
| `sum_u8` | 1.02 | 0.27 | 0.26 | 1.02 | 0.07 | 0.10 |
| `clz_sum` | 1.52 | 1.09 | 1.36 | 1.52 | 0.12 | 0.26 |
| `sum_i64` | 1.02 | 0.50 | 1.08 | 1.02 | 0.09 | 0.26 |
| `sum_if` | 1.03 | 1.02 | 1.28 | 1.03 | 0.10 | 1.52 |
| `popcnt_arr` | 4.38 | 1.89 | 7.03 | 1.03 | 0.10 | 0.26 |
| `sum_widen` | 1.02 | 0.54 | 1.06 | 1.02 | 0.11 | 0.27 |
| `dot_i32` | 0.70 | 0.54 | 1.32 | 0.70 | 0.09 | 0.14 |
| `i2d` | 1.31 | 0.39 | 0.29 | 1.31 | 0.18 | 0.20 |
| `stride2` | 0.53 | 0.27 | 1.02 | 0.53 | 0.07 | 0.09 |
| `tri` | 1.02 | 0.70 | 1.06 | 1.02 | 0.16 | 0.22 |
| `binsearch` | 61.37 | 20.70 | 36.64 | 67.03 | 10.59 | 36.62 |
| `divc` | 1.15 | 0.58 | 0.57 | 1.14 | 0.18 | 0.18 |
| `ctz_sum` | 1.19 | 0.83 | 1.38 | 1.13 | 0.18 | 1.15 |
| `cmp_mem` | 8.96 | 2.02 | 2.13 | 7.96 | 1.39 | 1.54 |
| `count_if` | 0.52 | 0.28 | 1.43 | 0.52 | 0.09 | 0.15 |
| `i2f` | 0.29 | 0.28 | 0.31 | 0.29 | 0.09 | 0.08 |
| `sum_i32` | 0.26 | 0.25 | 1.06 | 0.19 | 0.06 | 0.14 |
| `axpy_f` | 0.52 | 0.41 | 1.06 | 0.29 | 0.12 | 1.04 |
| `mulhi` | 1.28 | 1.40 | 1.51 | 1.27 | 0.58 | 1.52 |
| `stencil` | 0.48 | 0.52 | 1.61 | 0.49 | 0.25 | 1.59 |
| `struct_copy` | 0.26 | 0.26 | 0.19 | 0.24 | 0.24 | 0.14 |
| `slen` | 3.25 | 2.03 | 3.03 | 3.24 | 2.02 | 3.02 |
| `shift_var` | 1.65 | 1.19 | 1.10 | 1.65 | 1.21 | 1.10 |
| `andn` | 3.02 | 3.02 | 3.02 | 3.02 | 2.02 | 2.03 |
| `cond_store` | 1.51 | 1.05 | 1.28 | 1.29 | 1.04 | 1.51 |
| `horner` | 4.02 | 3.02 | 3.02 | 4.02 | 3.02 | 3.02 |
| `swap32` | 1.24 | 1.12 | 1.06 | 1.22 | 1.06 | 1.06 |
| `gather` | 1.03 | 1.02 | 1.06 | 1.03 | 0.89 | 1.06 |
| `prefix` | 1.20 | 2.03 | 1.06 | 1.21 | 2.03 | 1.07 |
| `sqrt_f` | 4.53 | 4.52 | 4.52 | 4.57 | 4.52 | 4.52 |
| `switch8` | 13.94 | 16.97 | 13.91 | 13.74 | 16.21 | 14.36 |
| `modv` | 6.04 | 6.09 | 6.03 | 6.04 | 6.04 | 6.03 |
| `dot_f` | 2.03 | 2.03 | 2.02 | 2.02 | 4.02 | 2.08 |
| `dot_d` | 2.03 | 2.02 | 2.02 | 2.02 | 4.02 | 2.03 |
| `hash_mul` | 4.02 | 4.02 | 4.02 | 4.02 | 4.02 | 4.02 |
| `crc_tab` | 8.02 | 8.02 | 8.02 | 8.02 | 8.02 | 8.02 |
| `rotl` | 2.02 | 2.02 | 2.02 | 2.02 | 2.02 | 2.02 |
| `fib` | 1.01 | 1.01 | 1.06 | 1.01 | 1.01 | 1.06 |
| `branchy` | 1.66 | 2.04 | 2.03 | 2.02 | 2.03 | 2.03 |
| `div64small` | 9.46 | 9.72 | 9.55 | 9.47 | 9.61 | 9.58 |
| `minmax_f` | 1.29 | 2.02 | 2.02 | 1.77 | 2.02 | 2.02 |
| `mul_arr` | 0.69 | 1.36 | 1.30 | 0.69 | 1.36 | 1.31 |
| `clamp_arr` | 0.74 | 2.27 | 1.95 | 0.66 | 2.04 | 1.55 |
| `add_arr` | 0.29 | 1.18 | 1.13 | 0.29 | 1.19 | 1.13 |
| `u8_avg` | 0.29 | 1.59 | 1.48 | 0.29 | 2.04 | 1.48 |
| `reverse` | 0.20 | 1.48 | 1.28 | 0.22 | 1.50 | 1.28 |

On `add_arr`, `mul_arr`, `clamp_arr`, `u8_avg` and `reverse` clang and gcc read the loop's bound again
every round and stay scalar; v++ uses the `restrict` of the local pointer.

## What is missing, by what it would give

Most of it is for every x86-64 CPU, and the first four are the vectorizer's.

1. ~~Reductions other than a sum~~ and
2. ~~sums wider than their elements~~: done, see below.  Left of them: the largest of 8-byte integers (no
   8-byte lane compare before SSE4.2), sums of signed bytes and of products of bytes (`pmaddwd`), and on arm64
   the largest and smallest (if-conversion keeps their branch there, so the vectorizer sees no select) and
   byte sums into 64 bits.
3. ~~256-bit vectors with AVX2, 512-bit ones for Zen 5~~: done for lanes of 32 and 64 bits side by side in memory.  Still
   at 128 bits: lanes of 8 and 16 bits, records and strides, sums of floats, and loops with a value from the round before.
4. **Lane forms** of `(double)i`, of a division by a constant, of shifts by a variable (AVX2) and of popcount,
   leading and trailing zeros (`i2d`, `divc`, `popcnt_arr`, `clz_sum`, `ctz_sum`): 2 to 10 times.
5. **`memcmp(p, q, 16) == 0`** (`cmp_mem`): 9.0 cycles, clang 2.0.
6. **A binary search over a constant length** (`binsearch`): 61 cycles, clang 21, gcc 37.  Not looked into.
7. ~~A multiplication by 2^n - 1 as a shift and a subtraction~~: done (`multiply-steps`), see the guides' rules below.
8. ~~`andn` with BMI~~: done, with `blsi`, `blsmsk`, `tzcnt` and `lzcnt`.
9. **Conditional sums and stores through masks** (`sum_if`, `cond_store`), with AVX2 or AVX-512.
10. **Idioms**: the loop that counts ones as `popcnt` (`popcnt_loop`), a sum of a line as its formula (`tri`).
11. **A sum kept in memory**: one into a member of the returned struct is a store each round, and the loop
    stays scalar.

### Reductions on lanes, before and after

Cycles an element, the least of three runs on the Ryzen 7 9700X.  The table above has the numbers before.

| Kernel | before | x86-64 | clang | gcc | x86-64-v2 | znver5 | clang, znver5 |
|---|---|---|---|---|---|---|---|
| `max_red` | 5.02 | 0.84 | 0.76 | 3.02 | 0.17 | 0.26 | 0.06 |
| `or_red` | 1.02 | 0.25 | 0.24 | 1.02 | 0.23 | 0.16 | 0.06 |
| `xor_red` | 1.02 | 0.25 | 0.25 | 1.02 | 0.24 | 0.17 | 0.06 |
| `sum_i64` | 1.02 | 0.50 | 0.50 | 1.08 | 0.29 | 0.30 | 0.09 |
| `sum_widen` | 1.02 | 0.52 | 0.54 | 1.06 | 0.52 | 0.42 | 0.11 |
| `sum_u8` | 1.02 | 0.08 | 0.27 | 0.26 | 0.08 | 0.08 | 0.07 |
| `sad_u8` | 2.02 | 0.09 | 0.28 | 0.13 | 0.09 | 0.09 | 0.09 |

At `-march=x86-64` they are level with clang or ahead; what is left at znver5 is the width of the vectors (item 3).

Four other things kept such loops scalar or slow, and are fixed with them:

- The lanes took their width from the loop's first load.  Where that is the bound, an `int` read again
  each round from an object, a sum of 8-byte elements stayed scalar.  A load whose address does not vary no
  longer counts.
- `abs`, `labs` and `llabs` were calls in C++ (`std::abs` of an integer too), and a call keeps a loop
  scalar.  `math-calls` computes them.
- `x < 0 ? -x : x` stayed a branch in C, whose front end writes `neg`: if-conversion knew `sub` only.
- The largest of 8-byte integers was taken as an ordered reduction, each lane taken out and compared:
  3.4 cycles an element for the scalar loop's 2.0.  It is left scalar.

LLVM's x86 back end also has passes for what these kernels do not reach: a load that would wait for a wider
store (`X86AvoidStoreForwardingBlocks`), the domain of a vector instruction (`ExecutionDomainFix`),
`cmov` back to a branch in a loop (`X86CmovConversion`), the order of long chains of additions (`MachineCombiner`)
and shorter forms of vector constants (`X86FixupVectorConstants`).  Whether v++ loses anything there is not measured.

## The guides, rule by rule

The other way round: what the optimization guides ask of a compiler, and whether v++ does it.  Read for it:
AMD's guide for Zen 5 (58455, 1.00), Agner Fog's microarchitecture and assembly manuals, GCC's
`x86-tune.def` and LLVM's `X86.td`.  Intel's list of coding rules was not read.  Latencies are measured on the
Ryzen 7 9700X.

| Rule | v++ |
|---|---|
| A compare or an `add`, `sub`, `and`, `inc`, `dec` right in front of its branch (one operation) | done; step tests read the step's flags |
| `mov a, b` right in front of the operation on a | done by the two-address pass |
| `xor` to clear a register, also in front of `setcc`; no `mov $0` | mostly; a `mov $0` is left where flags are live |
| `pxor` in front of conversions and `sqrt` that keep the upper lanes | done |
| `tzcnt`, `bsf` and `blsr` wait for their destination | done for Zen 5 (tuning table) |
| `mfence` is slow, a locked `or` is not | done |
| FMA for a product and a sum | **done here, in C**; C++ has none yet, see below |
| ... but not where a loop carries the addend | **done here** for Zen 5 (tuning table) |
| `andn`, `blsi`, `blsmsk`, `lzcnt` with BMI and LZCNT | **done here**: `not` and `and` 2 cycles, `andn` 1; `bsr` and `xor` 2, `lzcnt` 1 |
| `imul` by a constant as `lea`, `shl`, `sub` where two are enough | **done here**: 3 cycles, 2 |
| Several accumulators for a sum | done for integers (tuning table); a floating-point sum may not be reordered |
| Loops aligned to 64 bytes, targets to 16 | done |
| A load never wider than the store it reads | `promote`; not measured on large programs |
| 256- and 512-bit vectors | done for lanes of 32 and 64 bits side by side; the others are at 128 |
| Bytes loaded or stored one by one as one word | missing for loads in little-endian order |
| `c >= '0' && c <= '9'` as one subtraction and compare | missing in some forms |
| `floor`, `ceil`, `trunc` through `roundsd` (SSE4.1) | missing: calls |
| `memcmp(p, q, 16) == 0` in place | missing: 9.0 cycles, clang 2.0 |
| `shld` avoided, 128-bit shifts by a variable | longer than clang's |
| `bzhi`, `bt`, `bts`, `movbe` | missing; no measured loss |
| Values in registers, not on the stack | SQLite: 57,000 instructions touch the stack, clang's about 20,000 |

### What it gave

llvm-test-suite's SingleSource, `-O2 -march=znver5`, user cycles, the least of 8 runs, before = 1:

| Program | now | clang |
|---|---|---|
| Misc/flops-6 | 0.683 | 0.659 |
| Misc/flops-5 | 0.701 | 0.668 |
| Misc/flops-8 | 0.703 | 0.677 |
| Misc/flops-3 | 0.715 | 0.668 |
| Misc/flops-4 | 0.721 | 1.000 |
| Misc/flops-1 | 0.817 | 0.807 |
| CoyoteBench/lpbench | 0.922 | 0.598 |
| Misc/oourafft | 0.935 | 0.781 |
| BenchmarkGame/n-body | 0.949 | 0.905 |
| CoyoteBench/fftbench (C++, no fma) | 1.022 | 1.065 |

All of that is FMA.  **The bit instructions and the products by constants made no program measurably
faster**: without FMA the 73 programs were at 0.995 of the cycles, which is noise, and Stockfish's `bench 16 1 11` at
3.09 G cycles for 3.10 G (clang 3.01 G).  They stay because the code is shorter and no slower.

Two things the measurements corrected:

- `z * z` of a `_Complex` was 13 % slower in `Misc/mandel-2` when fused: the loop's test had both squares
  already, and the subtraction of two known values became a multiplication.  Clang fuses nothing in a complex
  product, and v++ now does not either.
- A product by a power of two is a `shl`, which writes its operand; treating it as `imul`, with a
  destination of its own, cost a copy.

Where clang is still far ahead, it is the width of the vectors: puzzle (0.10 of v++'s cycles), matmul_f64_4x4 (0.12), dt
(0.25), Shootout's matrix (0.50) and ary3 (0.54).

**C++ does not fuse.**  Its front end builds VIR itself and has no contraction, on arm64 neither; clang's default does.
It needs `-ffp-contract` and the pragmas (`STDC FP_CONTRACT`, `clang fp contract`), which that front end accepts
and ignores.
