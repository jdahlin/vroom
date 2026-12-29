/* __builtin_fabsf128 and __builtin_copysignf128: the sign bit of a binary128 alone, of a constant and of a NaN too
   (compiler-rt's __divtc3 and __multc3 call them where __has_builtin says so) */
#ifdef __SIZEOF_FLOAT128__
typedef __float128 Q;
static int failed;
/* the high word of q is as said, the low one 0 */
static void bits(unsigned long long high, Q q)
{
	if (*(unsigned __int128 *)&q != (unsigned __int128)high << 64)
		failed = 1;
}
Q magnitude(Q x) { return __builtin_fabsf128(x); }
Q sign_of(Q x, Q y) { return __builtin_copysignf128(x, y); }
int calls;
static Q next(Q x) { calls++; return x; }
int main(void)
{
	volatile Q zero = 0;
	Q nan = zero / zero;
	bits(0x3fff800000000000, magnitude(-1.5Q)); bits(0x4000000000000000, magnitude(2)); bits(0x0000000000000000, magnitude(-zero));
	bits(0xbfff800000000000, sign_of(1.5Q, -0.0Q)); bits(0x4000800000000000, sign_of(-3, 1)); bits(0xc000800000000000, sign_of(-3, -1));
	bits(0x7fff800000000000, sign_of(nan, 1)); bits(0xffff800000000000, sign_of(nan, -1)); bits(0x7fff800000000000, magnitude(nan));
	bits(0xbfff000000000000, __builtin_copysignf128(1.0Q, -2.0Q)); bits(0x3fff000000000000, __builtin_fabsf128(-1.0Q));
	bits(0xc001000000000000, __builtin_copysignf128(next(4), next(-1)));
	return failed || calls != 2;
}
#else
int main(void) { return 0; }
#endif
