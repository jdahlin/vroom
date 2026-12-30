# x86 intrinsics through VIR: what is left

Open steps with an issue: [#2029](https://github.com/jdahlin/vroom/issues/2029), [#2116](https://github.com/jdahlin/vroom/issues/2116).

The aim is what clang does: an intrinsic is a value and an operation the
optimizer sees, not a block of bytes.  Of the 1756 builtins measured in clang 23,
482 become generic IR and 1274 a target intrinsic, nearly all of those one
instruction.

| Step | Status |
|---|---|
| XV0 Stockfish as the measure, SSE2 and AVX2 | done |
| XV1a, XV1b 128-bit vector values from source, kept in registers | done |
| XV1c vector shifts, comparisons, shuffles; vector parameters and results | part |
| XV2 the `x86` operation (`Op::X86`) and its instruction table (`frontend/x86-instructions.h`) | done for what Stockfish uses |
| XV3 256 bits: `i64x4`, `vzeroupper`, VEX forms | done, without the calling convention |
| XV4 the rest of SSE to AVX2, by family | open |
| XV5 AVX-512: `i64x8`, `vpdpbusd`, `zmm16`-`zmm31`, load folding | done; mask registers open |
| XV6 delete the stencils | open |

What a builtin outside the table gets is a **stencil**: clang's machine code for
it, copied (`arch/x64/codegen/x86-stencils.h`, 4588 lines, made by
`tools/gen-x86stencils.py`).  It works (`vtest x86-intrinsics`: 2101 cases) and
nothing can optimize it.  A builtin's stencil is deleted in the change that
gives it a table row or a generic operation; that suite stays green.

## Open

- **XV1c, XV4**: operand comparisons that need inversion or a sign bias, 32-bit
  multiply, the lane expansions (`madd`, `mulhi`, `packus`, saturation) as one
  instruction, 256-bit shift operators and shuffles (two halves today).
- **The calling convention**: 32- and 64-byte vector arguments and results.
  A static function that takes one is inlined instead; otherwise the function is
  refused.
- **Mask registers** as values.  A mask is an integer in a general register: 512-bit
  compares, blends, `vpternlog`, compress, expand, masked loads and stores of any width and
  (in C++) the `k` operations use it so
  (2026-12-27; simdutf's validate_utf8 4.8 to 63 GB/s, simdjson's minify 5.2 to 40).
  Still stencils: the other `_mask` intrinsics (masked
  arithmetic), every 128- and 256-bit mask form, and in C the `k` operations.
  EVEX rounding and broadcast.
- **XV6**: delete `x86-stencils.h` and its generator, or keep it for the few
  the table cannot express.

Stockfish's speed as last measured here (2026-11, nodes/second, vcc against
clang): AVX2 1406 k against 1979 k, AVX-512 1594 k against 2157 k.
