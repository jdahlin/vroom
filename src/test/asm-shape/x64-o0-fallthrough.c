/* -O0: no jump to the block that follows, as clang's -O0 instruction selection emits none.
 *
 * Why: the return went to the epilogue's block through a jmp to the very next instruction
 * (llvm-test-suite spectral-norm's eval_A: one more instruction per call, in its hottest loop).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * WITHOUT: eval_A: ^jmp$
 */
double eval_A(int i, int j) { return 1.0 / ((i + j) * (i + j + 1) / 2 + i + 1); }
