/* vcc-requires: cpu=x86_64 */
/* flags: -std=gnu23 */
/* The library's functions of a _Float16 (the float's, rounded) and of a __float128 */
_Static_assert(_Generic(__builtin_sinf128(1), __float128: 1), "");
_Static_assert(__builtin_fmaxf16(1, 2.5f) == 2.5f, "");
_Static_assert(__builtin_inff16() > 65504, "");
_Static_assert(__builtin_huge_valf128() == __builtin_inf(), "");

__attribute__((noinline)) static int halves(_Float16 a, _Float16 b)
{
	_Float16 s, c;
	int e;
	__builtin_sincosf16(b - b, &s, &c);
	return __builtin_sqrtf16(a) != 1.5f || __builtin_fmaxf16(a, b) != b ||
	       __builtin_fminf16(a, b) != a || __builtin_floorf16(a) != 2 ||
	       __builtin_ceilf16(a) != 3 || __builtin_truncf16(-a) != -2 ||
	       __builtin_roundf16(a * 2) != 5 || __builtin_rintf16(a) != 2 ||
	       __builtin_roundevenf16(a * 2) != 4 ||
	       __builtin_fmaf16(a, b, a) != 20.25f + 0 * a ||
	       __builtin_fabsf16(-a) != a || __builtin_copysignf16(a, -b) != -a ||
	       __builtin_powf16(b, 2) != 64 || __builtin_fmodf16(b, 3) != 2 ||
	       __builtin_ldexpf16(a, 2) != 9 || __builtin_log2f16(b) != 3 ||
	       __builtin_exp2f16(3) != b || __builtin_frexpf16(b, &e) != 0.5f ||
	       e != 4 || s != 0 || c != 1 || __builtin_canonicalizef16(a) != a ||
	       __builtin_nanf16("") == a ||
	       /* rounded to the type's 11 bits */
	       __builtin_sqrtf16(2) != (_Float16)1.41421356f;
}

__attribute__((noinline)) static int quads(__float128 a, __float128 b)
{
	__float128 whole;
	int e;
	return __builtin_sqrtf128(a) != 1.5 || __builtin_fmaxf128(a, b) != b ||
	       __builtin_floorf128(a) != 2 || __builtin_fmaf128(a, b, a) != 20.25 ||
	       __builtin_powf128(b, 2) != 64 || __builtin_lrintf128(b) != 8 ||
	       __builtin_ldexpf128(a, 2) != 9 || __builtin_frexpf128(b, &e) != 0.5 ||
	       e != 4 || __builtin_modff128(a, &whole) != 0.25 || whole != 2 ||
	       __builtin_nanf128("") == a || __builtin_inff128() < b ||
	       __builtin_fabsf128(-a) != a;
}

/* a signaling NaN keeps its bits */
static int signaling(void)
{
	_Float16 h = __builtin_nansf16(""), one = __builtin_nansf16("1");
	__float128 q = __builtin_nansf128(""), p = __builtin_nansf128("1");
	unsigned short bits[2];
	unsigned long long wide[4];
	__builtin_memcpy(&bits[0], &h, 2);
	__builtin_memcpy(&bits[1], &one, 2);
	__builtin_memcpy(&wide[0], &q, 16);
	__builtin_memcpy(&wide[2], &p, 16);
	return bits[0] != 0x7d00 || bits[1] != 0x7c01 || wide[0] ||
	       wide[1] != 0x7fff400000000000 || wide[2] != 1 ||
	       wide[3] != 0x7fff000000000000;
}

#if !__has_builtin(__builtin_sinf16) || !__has_builtin(__builtin_sinf128)
#error "not known"
#endif

int main(void)
{
	return halves(2.25f, 8) | quads(2.25, 8) << 1 | signaling() << 2;
}
