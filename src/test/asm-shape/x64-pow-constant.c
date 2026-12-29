/* pow with the exponent 2 is a multiplication where errno is not looked at, and 1 to any power is 1.
 *
 * Why: C++ expression templates write pow(x, n) for every power, and the exponent is a constant once
 * they are inlined (llvm-test-suite's tramp3d-v4 spent a third of its time in such calls).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -fno-math-errno
 * WITH: square: mulsd
 * WITHOUT: square: call|jmp
 * WITHOUT: one: call|jmp
 * WITH: cube: jmp|call
 */
double pow(double, double);
static double power(double x, const double *n) { return pow(x, *n); }
double square(double x) { double n = 2; return power(x, &n); }
double one(double x) { return pow(1.0, x); }
double cube(double x) { return pow(x, 3.0); }
