# Why vcc's Skia is larger than clang's (2026-12-01)

Question: libskia `.text` is 16.7 MB from vcc against 2.5 MB from clang.
Where do the 14.1 MB go?

## Method

Trees (same `args.gn`, x86-64 Linux, `-O3 -fPIC -fvisibility=hidden
-ffunction-sections -fdata-sections -fno-exceptions -fno-rtti
-stdlib=libc++ -std=c++20`, no `-g`, no `-fno-plt`; the SkOpts/skcms files add
`-mavx2 -mfma ...`/`-mavx512*` as Skia's GN does):
`out/full-clang/` (clang 23) and `out/size-new2/` (v++ from `origin/main`
at 9031999f4, built by vbuild's ninja: `ninja libskia.a libskcms.a`).

* Per object: `llvm-size -A` `.text*` sum, vcc minus clang, same object name.
* Per function: `llvm-nm -S`, same mangled name in the same object.
* Why VIR rejects a function: `-fvir-stats` (reason counts) and, not
  committed, `virbuild_fail` printing `__LINE__` plus the builtin's stencil
  name or the operator and lane type at the failing site.

## Result

Total `.text` gap 14.1 MB (clang 2.55, vcc 16.66 MB).  Other sections are
not the problem: `.eh_frame` 0.44 -> 0.61 MB, `.rodata` 0.26 -> 0.15 MB,
`.data` 70 -> 88 KB; every `.text.*` section is 16-byte aligned in both
(padding is not a factor).  `.rela` is a similar size in both.

| rank | cause | bytes | share |
|---|---|---|---|
| 1 | SkOpts/skcms SIMD pipeline objects: ml4 4.12 MB, ml3 2.57, skcms Skx 1.73, `SkOpts.o` (sse2) 1.28, skcms Hsw 0.87, skcms baseline 0.50 (clang: 0.1 MB each for ml3/ml4, 30 KB skcms) | 11.1 MB | 79% |
| 2 | Vector code in the rest of Skia (skvx `float4` loops: `SkMatrix::Scale_pts` 151 -> 1502 B, `Affine_vpts` 231 -> 1409, SkSL RP builder, blitters, SkPixmap...) | ~1.9 MB | 14% |
| 3 | Plain scalar code, where VIR does compile: non-SIMD objects 1.93 MB (clang) -> 4.22 MB (vcc), 2.19x on average; includes inlining and code-quality differences | ~0.3 MB net after 2; 2.3 MB if vector code is counted here | 2% |
| 4 | everything else (`.eh_frame` +0.18 MB, COMDAT duplicates, data) | ~0.8 MB | 5% |

(2 and 3 overlap: the non-SIMD gap is 2.3 MB, of which the vector-using
functions are most.  The split between them was measured on SkMatrix only.)

### Cause 1 in detail: functions VIR rejects

`-fvir-stats` on the three SkOpts objects: 142 (ml4), 148 (ml3), 129 (sse2)
of ~695 functions fall to the direct -O1 emitter.  They are the pipeline
stages that take eight 16/8/4-lane float vectors; fallback code is 20-60x
the size of clang's, because the direct emitter does a 512-bit operation as
16 scalar lane operations and keeps every vector in memory
(`vmovss`/`vsubss` dominate the disassembly of `Exec_pq_rgb`: 237 KB
against clang's 1.3 KB).  Failing sites, by count:

* `virbuild_vector_operation` ends in `virbuild_fail` (lower-value.cpp,
  the line after `virbuild_vector_lanes`) for integer-vector operators that
  `x64_vector_operation_exists` says exist but `virbuild_vector_lanes` cannot
  lower: `*` with one scalar operand on 64-bit lanes (22 sites in
  `SkOpts.o`), `<` on unsigned vectors (SSE2/AVX2 have only signed
  compares; 38 sites), scalar `-` vector (25), `!=` (4).  About 100 of the
  113 failing functions of the sse2 object.
* 512-bit stencils the `virbuild_float_builtin` shortcut did not take:
  `ia32_rndscaleps_mask` (28 of 33 failing functions of
  `skcms_TransformSkx`), `ia32_vcvtph2ps512_mask`, `ia32_vcvtps2ph512_mask`
  (2 each), `ia32_gathersiv16si`.
* `value_type_mismatch` (F64 -> F32 conversion in
  `virbuild_value_convert_in_block`; `hsl_to_rgb`, `rgb_to_hsl`, `Exec_pq_*`
  15 functions in skcms Skx): a double value where a float is expected, in
  code with float constants; not located.
* `x64_unsupported_instruction` (`u2f.f32`, an unsigned-to-float
  conversion: 6/8 functions), `float_load_size` (ml3 `load_f16`, 10),
  `x64_slot_size` (3).

### Cause 3 and the rest

`Scale_pts`, `Trans_pts`, `Affine_vpts` are skvx::Vec<4,float> code; the
same-object scalar functions are 1.0-1.5x clang's.  Not measured in
detail: the instruction-level comparison of compiled functions (inlining,
spills).  Not a gap source at this scale.

## Estimated saving and the cheapest fix

1. The ~420 SIMD-pipeline functions: if VIR compiled them, at the ratio of
   the VIR-compiled 553 of ml4's 695 (the object averages 100 KB in
   clang) the SIMD objects would go from 12.0 MB to ~1.5-2 MB: **8-10 MB**.
   Cheapest fix: the lowering of the integer-vector operators above in
   `virbuild_vector_lanes` (unsigned compare by bias + signed compare, `*`
   by 64-bit lane via `pmuludq`/`vpmullq`, scalar-left `-` by splat), then
   `u2f.f32`.  Each is its own change of more than 50 lines.
2. Stencils: `rndscaleps_mask` with a mask the walker knows only as the
   constant parameter of an inlined header function (see below):
   measured, done.  `vcvtph2ps`/`vcvtps2ph` 512-bit and the gather: next,
   small each.
3. `value_type_mismatch`: locate it (one function of the 15 is enough),
   likely a float constant built as F64; **~0.7 MB** in skcms Skx/Hsw alone.

## Update: what the SIMD objects cost and what was done (same day)

Per-function measurement of the SIMD objects showed the gap was three things,
not one: functions VIR refused (the direct emitter, 20-60x clang), VIR-built
functions that did a vector operation lane by lane through scalar registers
and memory, and vectors that went through the frame as two i64 halves (no
slot promotion).  `-fvir-report` now prints the failing builtin
(`...: ia32_gathersiv16si`) and `type N read as M`; `-fvir-stats` as before.

libskia `.text` (clang 2 485 KB): 16 658 KB at the start, **7 758 KB** now
(`out/size-new2`, the whole tree rebuilt).  The six SIMD objects went from
11.1 MB over clang's to 3.1 MB over (ml4 3 516 -> 1 126 KB, ml3 2 662 ->
839, skcms Skx 1 764 -> 568, SkOpts.o 1 388 -> 435, skcms Hsw 903 -> 188,
baseline 523 -> ~100).  The linked drawing program's text is 8.1 MB (16.3
before; 11.85 with --gc-sections) and its output is byte-identical to
clang's (`md5 c5cdb33e541e`).  Commits on this branch, in order:

| change | what | saved (libskia) |
|---|---|---|
| mask constants of inlined header functions | `rndscaleps_mask` (floor), dword compare predicates | 0.3 MB |
| 16-byte integer vector plans in VIR | unsigned `<`, `<=`, `!=`, 32-bit `*`, scalar-left `-`, unary `-` (the direct emitter's plan, as VIR ops) | 0.6 MB |
| vector call arguments as one value | the argument copy was two i64 (never promoted); also `memcpy` of a vector (`load<F>`, `store<F>`, `bit_pun`) | 0.7 MB |
| a register written in an earlier block keeps its type | `type 4 read as 3` (F64 read as F32) after an inlined call | 0.5 MB |
| stencils as one instruction | blendvps, vcvtps2dq, vrcpps, vblendmps/vpblendmd by a mask, cmpd512 predicates, 16-byte sqrt, extract halves, vperm*, vpblendd | 1.5 MB |
| float/int vectors with a scalar operand, wide | splat once and one instruction (was lane by lane); float negation; unsigned `/ 2^n` as a shift | 1.1 MB |
| `__builtin_convertvector` int<->float | one instruction (`Target::op_vector_convert`) | 0.2 MB |
| u64 -> float | branch-free in the builder (was refused) | 0.3 MB |
| gathers | `VIR_OP_X86_GATHER`, VSIB in the assembler (VEX and EVEX, byte-identical to llvm-mc) | 1.7 MB |

Method for the next round: `rank.py`-style loop (compile each SIMD object
with `-fvir-report`, sum `llvm-nm -S` sizes by failure reason); what is left,
by size: `vcvtph2ps512_mask` and `vcvtps2ph*` (half floats, 0.3 MB),
`gatherd_ps256` (mask built by `cmp_ps`, 0.2 MB), `pmovdw512_mask`,
`extracti32x8_mask` (0.3 MB), `permvardf512`, `cvttpd2dq256`, `ptestz/c256`
(together 0.1 MB), and, larger, the VIR-built functions themselves: 2.2 MB in
2 240 functions against clang's 0.4 MB, because 64-byte vectors in an AVX2
function (ml3) and 32-byte integer compares go lane by lane, the stage
functions keep eight vector arguments live across calls that clang inlines
(`add_int` is a loop of calls), and vectors are built from elements through
general registers (`vpblendd` chains).

x86 verification: vtest suite gcc -j 8` (all suites, 2 236 tests) and
`src/scripts/vcc-ctests.py` pass; the new tests are `src/test/vcc/vector-integer-planned.c`,
`vector-float-scalar-operand.c`, `vector-wide-integer-scalar.c`,
`vector-negate-divide.c`, `vector-convert-int-float.c`, `convert-u64-float.c`,
`avx512-select-blend.c`, `avx-extract-half.c`, `avx-gather.c`.  Note that
`vcc-ctests.py` compiles for arm64: an x86 test only runs under `vcc-x86.py`.

Later the same day: vectors wider than the register are done in register-wide
parts (a 64-byte vector in an AVX2 function is two ymm operations), half
floats (`convertvector` fp16 <-> float, F16C), gathers with a `cmp_ps` mask,
`vinsert*`.  Left: `pmovdw512`, `cvttpd2dq256`, `ptest`, `permvardf512`,
zmm compares to vectors (`vpmovm2d`, `vcmpps`), and the quality of the
VIR-built stage functions (see above).

Third round: libskia `.text` 6 574 KB (clang 2 485), linked drawing program
6.9 MB, output still byte-identical to clang's.  Added: dword->qword widening
(`vpmovzxdq`), qword->float/double (`vcvt[u]qq2ps/pd`, AVX512DQ), integer
narrowing (`vpmov[qd,qw,dw,db,wb]`), `vpmulld` on wide vectors, `vpermq/pd/d/ps`
by index, `pmovdw`, a float splat from elements as one broadcast, inline copy
of vectors of several registers.  SIMD objects over clang's: ml4 459 KB, skcms
Skx 361, SkOpts.o 330, ml3 314, skcms Hsw 144.  Left there: shuffles of wide
vectors (`gather_f16`), unsigned dword -> float without AVX-512, `ptest`,
`cvttpd2dq256`.  The rest of the gap (about 2.4 MB) is ordinary code: SkSL's
raster pipeline builder, parser and the like, 1.5-3x clang's.

Ordinary code (fourth round): libskia 6.15 MB, program 6.5 MB.  Instruction
counts over all of libskia: vcc 1.38 M, clang 0.63 M; of the excess, `movq`
is 300 K: stack reloads 102 K vs 16 K, spills 86 K vs 10 K, register copies
116 K vs 49 K.  Causes seen in single functions: aggregate copies of small
structs through memory (`memcpy $4, $3, 20` of a copy; clang's SROA removes
them), a boolean made of a `phi` of 0 and 1 and branched on again (no jump
threading), float constants made with `movq $imm; movd` at every use instead
of a pool load, redundant `movzbl`.  Done: `fabs`/`fabsf` calls as the
instruction, float constant folding in VIR, float compares as jumps on the
flags (`jne`+`jp`).  Each is under 1 % of the library; the next real step is
forwarding and removing aggregate copies of non-escaping structs, and
threading branches on constant phis.
