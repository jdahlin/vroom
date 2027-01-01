/* What the builtins ask of their arguments, as clang: constants and their ranges, floating-point and integer operands, and the conversions of a call */
int i, *p;
unsigned u;
float f;
double d;
const int ci = 1;
struct S { int a; } s;

void constants(void)
{
	(void)__builtin_object_size(p, 4);
	(void)__builtin_object_size(p, i);
	(void)__builtin_frame_address(65536);
	(void)__builtin_isfpclass(f, 1024);
	__builtin_prefetch(p, 2);
	__builtin_prefetch(p, 1, 4);
	__builtin_prefetch(p, i);
	__builtin_prefetch(p, 1, 2, 3);
	(void)__builtin_assume_aligned(p, 3);
	(void)__builtin_assume_aligned(p, (__int128)1 << 65 | 8);
	(void)__builtin_expect_with_probability(i, 1, 2.0);
	(void)__builtin_expect_with_probability(i, 1, d);
}

void operands(void)
{
	(void)__builtin_isnan(i);
	(void)__builtin_isnan(f, f);
	(void)__builtin_signbit(p);
	(void)__builtin_isgreater(i, u);
	(void)__builtin_isgreater(f, p);
	(void)__builtin_isless(f);
	(void)__builtin_fpclassify(0, 1, 2, p, 4, f);
	(void)__builtin_add_overflow(i, f, &i);
	(void)__builtin_add_overflow(i, i, &ci);
	(void)__builtin_add_overflow(i, i);
	(void)__builtin_sadd_overflow(i, i, &u);
	(void)__builtin_clzg(i);
	(void)__builtin_clzg(u, 1, 2);
	(void)__builtin_stdc_rotate_left(u, 1.5);
	(void)__builtin_reduce_add(i);
}

void conversions(void)
{
	(void)__builtin_expect(p, 1);
	(void)__builtin_clz(p);
	(void)__builtin_clz(s);
	(void)__builtin_nan(1);
	__builtin_memcpy(ci, p, 4);
	(void)__builtin_strlen(p);
	(void)__builtin_classify_type();
}
