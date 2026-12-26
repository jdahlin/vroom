/* A union that one ymm or zmm register holds, larger than its vector through another member, is on
 * the stack at its type's alignment once the vector registers are used up, as in clang (x86-64
 * System V): after one double, at 8 rounded up to 32, not to the register's 64.
 *
 * Why: the stack slot took the register's alignment, so a callee read past the argument.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v4
 * TEXT: past_registers: 40\(%rsp\)
 * TEXT: two_vectors: 40\(%rsp\)
 */
typedef float v8 __attribute__((vector_size(32)));
union wide { v8 a; float b[16]; };
union two { v8 a; v8 b[2]; };
float past_registers(double a, double b, double c, double d, double e, double f, double g,
                     double h, double i, union wide x) { return x.b[0]; }
float two_vectors(double a, double b, double c, double d, double e, double f, double g,
                  double h, double i, union two x) { return x.a[0]; }
