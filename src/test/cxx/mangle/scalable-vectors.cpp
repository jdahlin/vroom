// RUN: --target=aarch64-linux-gnu
/* AAPCS64 appendix C, [abi:mangling-compression]: SVE's types are vendor types,
   which are substitution candidates; a tuple of them has <arm_sve.h>'s name */
void two(__SVUint32_t, __SVUint32_t) {}
// MANGLE: _Z3twou12__SVUint32_tS_
void mixed(__SVBool_t, __SVUint32_t *, __SVBool_t, const __SVUint32_t &) {}
// MANGLE: _Z5mixedu10__SVBool_tPu12__SVUint32_tS_RKS0_
template <typename T> void of(T, T *) {}
template void of(__SVBool_t, __SVBool_t *);
// MANGLE: _Z2ofIu10__SVBool_tEvT_PS1_
void pair(__clang_svuint8x2_t *, __clang_svuint8x2_t &) {}
// MANGLE: _Z4pairP11svuint8x2_tRS_
