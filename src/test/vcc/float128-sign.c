/* __builtin_fabsf128 and __builtin_copysignf128: the sign bit of a binary128 alone, of a constant and of a NaN too
   (compiler-rt's __divtc3 and __multc3 call them where __has_builtin says so) */
#ifdef __SIZEOF_FLOAT128__
int printf(const char *, ...);
typedef __float128 Q;
static void bits(const char *s, Q q)
{
	unsigned __int128 b = *(unsigned __int128 *)&q;
	printf("%s %016llx %016llx\n", s, (unsigned long long)(b >> 64), (unsigned long long)b);
}
Q magnitude(Q x) { return __builtin_fabsf128(x); }
Q sign_of(Q x, Q y) { return __builtin_copysignf128(x, y); }
int calls;
static Q next(Q x) { calls++; return x; }
int main(void)
{
	volatile Q zero = 0;
	Q nan = zero / zero;
	bits("fabs", magnitude(-1.5Q)); bits("fabs", magnitude(2)); bits("fabs -0", magnitude(-zero));
	bits("copysign", sign_of(1.5Q, -0.0Q)); bits("copysign", sign_of(-3, 1)); bits("copysign", sign_of(-3, -1));
	bits("nan", sign_of(nan, 1)); bits("nan", sign_of(nan, -1)); bits("nan", magnitude(nan));
	bits("constant", __builtin_copysignf128(1.0Q, -2.0Q)); bits("constant", __builtin_fabsf128(-1.0Q));
	bits("once", __builtin_copysignf128(next(4), next(-1)));
	printf("%d\n", calls);
	return 0;
}
#else
int main(void) { return 0; }
#endif
