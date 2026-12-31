/* Arm's SVE values and the builtins on them: what clang refuses, and what vcc has no code for */
//% flags --target=aarch64-linux-gnu -std=c++20
#define SVE __attribute__((target("sve")))
SVE __SVBool_t range() { return __builtin_sve_svptrue_pat_b32(32); }
SVE __SVBool_t variable(int n) { return __builtin_sve_svptrue_pat_b32(n); }
SVE bool few(__SVBool_t p) { return __builtin_sve_svptest_any(p); }
SVE bool other(__SVBool_t p, __SVUint32_t v) { return __builtin_sve_svptest_any(p, v); }
SVE void thrown(__SVUint32_t v) { throw v; }
SVE void captured(__SVUint32_t v) { auto l = [v] {}; }
SVE void kept() { static __SVBool_t p; }
SVE unsigned long size(__SVBool_t p) { return sizeof p; }
void variadic(int, ...);
SVE void ellipsis(__SVBool_t p) { variadic(1, p); }
