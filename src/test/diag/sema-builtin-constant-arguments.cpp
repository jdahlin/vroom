/* diag-vxx-flags: -std=c++20  */
/* [impl.clang] the arguments of a builtin that shall be constants, and their ranges */
void f(int *p, int i, double d)
{
	__builtin_prefetch(p, 2);
	__builtin_prefetch(p, 1, 4);
	__builtin_prefetch(p, i);
	__builtin_prefetch(p, 1, 2, 3);
	(void)__builtin_frame_address(-1);
	(void)__builtin_alloca_with_align(10, 3);
	(void)__builtin_alloca_with_align(10, 4);
	(void)__builtin_expect_with_probability(i, 1, 2.0);
	(void)__builtin_expect_with_probability(i, 1, d);
}
template<int N> void g(int *p) { __builtin_prefetch(p, N); }
template void g<1>(int *);
template void g<2>(int *);
