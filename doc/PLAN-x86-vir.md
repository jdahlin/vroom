# x86 intrinsics through VIR: what is left

The aim is what clang does: an intrinsic is a value and an operation the
optimizer sees, not a block of bytes.  Of the 1756 builtins measured in clang 23,
482 become generic IR and 1274 a target intrinsic, nearly all of those one
instruction.

| Step | Status |
|---|---|
| XV0 Stockfish as the measure, SSE2 and AVX2 | done |
| XV1a, XV1b 128-bit vector values from source, kept in registers | done |
| XV1c vector shifts, comparisons, shuffles; vector parameters and results | part |
| XV2 the `x86` operation (`Op::X86`) and its instruction table (`frontend/x86-instructions.inc`) | done for what Stockfish uses |
| XV3 256 bits: `i64x4`, `vzeroupper`, VEX forms | done, without the calling convention |
| XV4 the rest of SSE to AVX2, by family | open |
| XV5 AVX-512: `i64x8`, `vpdpbusd`, `zmm16`-`zmm31`, load folding | done; mask registers open |
| XV6 delete the stencils | open |

What a builtin outside the table gets is a **stencil**: clang's machine code for
it, copied (`arch/x64/codegen/x86-stencils.inc`, 4588 lines, made by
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
- **Mask registers** as values (the `_mask` intrinsics), EVEX rounding and
  broadcast.
- **XV6**: delete `x86-stencils.inc` and its generator, or keep it for the few
  the table cannot express.

Stockfish's speed as last measured here (2026-11, nodes/second, vcc against
clang): AVX2 1406 k against 1979 k, AVX-512 1594 k against 2157 k.
