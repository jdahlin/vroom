/* -O0: no branch to the block that follows, as clang's -O0 instruction selection emits none.
 *
 * Why: the return went to the epilogue's block through a b to the very next instruction
 * (llvm-test-suite spectral-norm's eval_A: one more instruction per call, in its hottest loop).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O0
 * WITHOUT: eval_A: ^b$
 */
double eval_A(int i, int j) { return 1.0 / ((i + j) * (i + j + 1) / 2 + i + 1); }
