# Why vcc's Skia is larger than clang's (2026-12-01)

Question: libskia `.text` is 16.7 MB from vcc against 2.5 MB from clang.
Where do the 14.1 MB go?

## Method

Trees (same `args.gn`, x86-64 Linux, `-O3 -fPIC -fvisibility=hidden
-ffunction-sections -fdata-sections -fno-exceptions -fno-rtti
-stdlib=libc++ -std=c++20`, no `-g`, no `-fno-plt`; the SkOpts/skcms files add
`-mavx2 -mfma ...`/`-mavx512*` as Skia's GN does):
`out/full-clang/` (clang 23) and `out/size-new2/` (vpp from `origin/main`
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

## What was changed

`virbuild_float_builtin` (codegen/vir/lower-value.cpp): its `constant()`
helper read arguments with `cc::eval` only.  `_mm512_mask_floor_ps(x, -1, x)`
is an inline function in clang's header, so inside the copy the mask is the
parameter `__U`, which the walker holds as a constant
(`walk_symbol_constant_get_t`) that `cc::eval` does not see; the stencil
`ia32_rndscaleps_mask` was therefore never taken as `vrndscaleps`.  Now a
variable with a known constant value counts as one.  Measured on
`skcms_TransformSkx.cc`: VIR lowers 55 of 81 functions instead of 42,
`.text` 2.13 MB -> 1.81 MB; `libskia.a` 25.59 -> 25.27 MB.
`bench/vcc-ctests.py -j 8 --suite vcc`: 430/430.
