/* The types clang's type-generic vector builtins take */
typedef int V4 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));
typedef int V2 __attribute__((vector_size(8)));
V4 v;
V2 hv;
F4 fv;
int i, *p;
unsigned u;
float f;
double d;

void lanes(void)
{
	(void)__builtin_elementwise_sin(i);
	(void)__builtin_elementwise_sin(v);
	(void)__builtin_elementwise_sin();
	(void)__builtin_elementwise_sin(f, f);
	(void)__builtin_elementwise_pow(f, d);
	(void)__builtin_elementwise_fma(f, f, d);
	(void)__builtin_elementwise_ldexp(f, f);
	(void)__builtin_elementwise_ldexp(fv, i);
	(void)__builtin_elementwise_ldexp(f, v);
	(void)__builtin_elementwise_ldexp(fv, hv);
	(void)__builtin_elementwise_pdep(f, f);
	(void)__builtin_elementwise_fshl(i, i, u);
	(void)__builtin_elementwise_min(p, p);
	(void)__builtin_elementwise_max(i, u);
	(void)__builtin_elementwise_add_sat(f, f);
	(void)__builtin_elementwise_sqrt(fv, f);
	(void)__builtin_reduce_maximum(v);
	(void)__builtin_reduce_assoc_fadd(f);
	(void)__builtin_reduce_in_order_fadd(fv);
}
