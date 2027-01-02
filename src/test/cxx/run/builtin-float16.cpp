//% xfail when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* [impl.clang] the library's functions of a _Float16: the float's, rounded */
#if !__has_builtin(__builtin_fmaxf16)
#error "not known"
#endif
/* (ldexpf and frexpf are inline functions of Microsoft's <math.h>, in no library; clang calls frexp there: #2407) */
#ifdef _WIN32
static bool exponents(_Float16, _Float16)
{
	return true;
}
#else
static bool exponents(_Float16 a, _Float16 b)
{
	int e;
	return __builtin_ldexpf16(a, 2) == 9 && __builtin_frexpf16(b, &e) == 0.5f && e == 4;
}
#endif
template<class T> __attribute__((noinline)) static _Float16 larger(T a, T b)
{
	return __builtin_fmaxf16(a, b);
}
constexpr _Float16 constant = __builtin_fmaxf16(1, 2.5f);
static_assert(constant == 2.5f);
static_assert(__is_same(decltype(__builtin_sqrtf16(1)), _Float16));

__attribute__((noinline)) static bool good(_Float16 a, _Float16 b)
{
	return __builtin_sqrtf16(a) == 1.5f && larger(a, b) == b &&
	       larger(1.f, 2.f) == 2 && __builtin_floorf16(a) == 2 &&
	       __builtin_fmaf16(a, b, a) == 20.25f &&
	       __builtin_copysignf16(a, -b) == -a &&
	       __builtin_powf16(b, 2) == 64 && exponents(a, b) &&
	       __builtin_sqrtf16(2) == static_cast<_Float16>(1.41421356f);
}

int main()
{
	return !good(2.25f, 8);
}
