/* On Windows x64, where long double is double, a long double builtin calls the UCRT's l function, as clang does,
 * except the C89 functions (the UCRT has no sinl: <math.h> defines it inline) and clang's intrinsics (ceil).
 *
 * Why: vcc called the double function for every one (csqrt for csqrtl, cabs for cabsl), which clang does not;
 * complex-long-double-abi's call of csqrt also failed under Wine.  The rule is frontend/microsoft-long-double.h.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O0
 * MATCH: root: callq?\s+csqrtl\b
 * MATCH: size: callq?\s+cabsl\b
 * MATCH: cube: callq?\s+cbrtl\b
 * MATCH: sine: callq?\s+sin\b
 * MATCH: up: callq?\s+ceil\b
 */
typedef _Complex long double C;
extern "C" {
C root(C z) { return __builtin_csqrtl(z); }
long double size(C z) { return __builtin_cabsl(z); }
long double cube(long double x) { return __builtin_cbrtl(x); }
long double sine(long double x) { return __builtin_sinl(x); }
long double up(long double x) { return __builtin_ceill(x); }
}
