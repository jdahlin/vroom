/* __builtin_powi with a constant exponent is the multiplications of __powidf2, without the call.
 *
 * Why: libstdc++'s std::pow(double, int) is __builtin_powi in C++98, and clang expands it
 * (llvm-test-suite's tramp3d-v4 squares a number that way for every cell).
 *
 * TARGET: x86_64-linux-gnu
 * WITH: square: mulsd
 * WITHOUT: square: call|jmp
 * WITHOUT: fifth: call|jmp
 * WITH: inverse: divss
 * WITHOUT: inverse: call|jmp
 * WITH: any: jmp
 */
double square(double x) { return __builtin_powi(x, 2); }
double fifth(double x) { return __builtin_powi(x, 5); }
float inverse(float x) { return __builtin_powif(x, -3); }
double any(double x, int n) { return __builtin_powi(x, n); }
