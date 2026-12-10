/* -O0: an element of a row of a two-dimensional array parameter (b[1][1]) is one operand
 * 40(%rax), as clang: the row's offset and the element's add up, not a leaq 32(%rax) first.
 *
 * Why: llvm-test-suite Misc matmul_f64_4x4 (mul4's B[i][j], 73 leaq).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: element: \tmovsd\t40\(%rax\), %xmm0
 * NO-TEXT: element: \tleaq\t
 */
double element(const double b[4][4]) { return b[1][1]; }
