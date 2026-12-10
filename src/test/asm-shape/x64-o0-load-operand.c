/* -O0: a local read by an add, sub, and, or, xor or imul is that instruction's memory operand
 * (addl -8(%rbp), %eax), as clang's -O0 does, not a load into a register first.
 *
 * Why: every arithmetic use of a local cost a movslq and a lea (llvm-test-suite
 * spectral-norm's eval_A: three of its loads, in its hottest call).  A lea becomes an add
 * only where the flags are written again before anything reads them.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: eval_A: \taddl\t-\d+\(%rbp\), %e[a-z]+
 * NO-TEXT: eval_A: \tleal\t\(%r[a-z0-9]+,%r[a-z0-9]+,1\), %e[a-z]+\n\tleal\t1\(
 * TEXT: f: \tsubl\t-\d+\(%rbp\), %e[a-z]+
 * TEXT: f: \timull\t-\d+\(%rbp\), %e[a-z]+
 * TEXT: f: \txorl\t-\d+\(%rbp\), %e[a-z]+
 */
double eval_A(int i, int j) { return 1.0 / ((i + j) * (i + j + 1) / 2 + i + 1); }
int f(int a, int b, int c) { return ((a - b) * c) ^ a; }
