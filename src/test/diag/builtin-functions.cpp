/* diag-vxx-flags: -std=c++20 --target=x86_64-linux-gnu */
/* what the builtins that are functions of the front end's own text refuse (frontend/builtin-bodies.h) */
typedef int V4 __attribute__((ext_vector_type(4)));
typedef int V8 __attribute__((ext_vector_type(8)));
typedef bool M4 __attribute__((ext_vector_type(4)));

void f(M4 m, V4 v, V8 wide, const int *p, double *d)
{
	__builtin_masked_load(v, p);
	__builtin_masked_store(m, v, d);
	(void)__builtin_masked_gather(m, wide, p);
	__builtin_masked_load(m);
	(void)__builtin_annotation(1.5, "x");
	int x;
	__builtin_function_start(x);
	__builtin_set_flt_rounds();
}
