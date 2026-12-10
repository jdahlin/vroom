/* A float or double constant is a load from the function's constant pool (.LCPI, in
 * .rodata.cst8), and +0.0 is xorps, as clang emits them: not movabsq into a general register
 * then movq into the vector register.
 *
 * Why: llvm-test-suite spectral-norm and mandel at -O0: cycles 1.66 and 1.48 of clang's,
 * mostly the general-to-vector moves of their constants.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: k: \tmovsd\t\.LCPI\d+_0\(%rip\), %xmm\d+
 * TEXT: k: \txorps\t(%xmm\d+), \1
 * NO-TEXT: k: \tmovabsq\t
 * TEXT: g: \tmovss\t\.LCPI\d+_0\(%rip\), %xmm\d+
 */
double k(double x) { return x * 2.5 + 0.0; }
float g(float x) { return x * 1.5f; }
