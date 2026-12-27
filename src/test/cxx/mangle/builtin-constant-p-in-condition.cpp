// [abi:mangle.expression]: __builtin_constant_p in a signature is a call of the
// builtin function clang declares.
// MANGLE: _Z4onlyUa9enable_ifIXclL_Z20__builtin_constant_pEfL0p_EEEi
int only(int n) __attribute__((enable_if(__builtin_constant_p(n), "")))
{
    return n;
}
template <int N> struct S {};
// MANGLE: _Z5takesIiEv1SIXclL_Z20__builtin_constant_pEstT_EEE
template <class T> void takes(S<__builtin_constant_p(sizeof(T))>) {}
template void takes<int>(S<1>);
