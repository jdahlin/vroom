/* diag-mode: -c */
/* what vcc has no code for of Arm's SVE values is an error, never a wrong call */
//% flags --target=aarch64-linux-gnu -std=c++20
#define SVE __attribute__((target("sve")))
SVE __clang_svuint8x2_t pair(__SVUint8_t v) { return __builtin_sve_svcreate2_u8(v, v); }
SVE __SVUint32_t other(__SVUint32_t);
SVE __SVUint32_t tail(__SVUint32_t v) { [[clang::musttail]] return other(v); }
