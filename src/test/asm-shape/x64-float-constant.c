/* A float or double constant is in the function's constant pool (.LCPI, in .rodata.cst8), and
 * +0.0 is xorps, as clang emits them: not movabsq into a general register then movq into the
 * vector register.  Arithmetic and compares read the constant there themselves.
 *
 * Why: llvm-test-suite spectral-norm and mandel at -O0: cycles 1.66 and 1.48 of clang's,
 * mostly the general-to-vector moves of their constants.  At -O1 a load in front of each
 * mulsd was an instruction more than clang's in the flops programs and sphereflake.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: k: \tmulsd\t\.LCPI\d+_0\(%rip\), %xmm\d+
 * TEXT: k: \txorps\t(%xmm\d+), \1
 * NO-TEXT: k: \tmovabsq\t
 * TEXT: g: \tmulss\t\.LCPI\d+_0\(%rip\), %xmm\d+
 * TEXT: greater: \tucomisd\t\.LCPI\d+_0\(%rip\), %xmm\d+
 * TEXT: constant: \tmovsd\t\.LCPI\d+_0\(%rip\), %xmm0
 * NO-TEXT: constant: \tmovabsq\t
 */
double k(double x) { return x * 2.5 + 0.0; }
float g(float x) { return x * 1.5f; }
int greater(double x) { return x > 2.5; }
double constant(void) { return 2.5; }
