/* -O0: 1.0 / d returned computes into xmm0 itself, as clang: the constant goes into xmm0, d
 * into another register, and no movaps follows the divsd.  divsd's result takes its first
 * operand's register, so d keeps out of the register the result is hinted to.
 *
 * Why: llvm-test-suite spectral-norm (eval_A returns 1.0 / (...)).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: eval_A: \tdivsd\t%xmm\d+, %xmm0\n
 * NO-TEXT: eval_A: \tmovaps\t
 */
double eval_A(int i, int j) { return 1.0 / ((i + j) * (i + j + 1) / 2 + i + 1); }
