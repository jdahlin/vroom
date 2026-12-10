/* -O0: an int parameter is stored to its slot as 4 bytes, as clang's -O0 does.
 *
 * Why: it was zero-extended (movl %edi, %edi) and stored as 8 bytes, though every read of
 * the slot reads 4 (llvm-test-suite spectral-norm's eval_A, called in its hottest loop).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: eval_A: \tmovl\t%edi, -\d+\(%rbp\)
 * NO-TEXT: eval_A: \tmovl\t%edi, %edi
 */
double eval_A(int i, int j) { return 1.0 / ((i + j) * (i + j + 1) / 2 + i + 1); }
