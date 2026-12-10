/* -O0: an int converted to double goes straight to cvtsi2sdl, as clang: no movslq of it first.
 * The walker reads the int back through long (ext.4u, ext.4s, trunc to i32); -O0's
 * fold-constants takes a trunc to i32 of 32-bit extensions of an i32 as that i32.
 *
 * Why: llvm-test-suite spectral-norm (eval_A: 1.0 / (... + i + 1), its hottest function).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: eval_A: \tleal\t1\(%rax\), %eax\n\tcvtsi2sdl\t%eax, %xmm\d+
 * NO-TEXT: eval_A: \tmovslq\t%eax, %rax\n\tcvtsi2sd
 */
double eval_A(int i, int j) { return 1.0 / ((i + j) * (i + j + 1) / 2 + i + 1); }
