/* flags: -std=c++20 */
/* [impl.clang]: the lane builtins that are functions of the unit say what their
   arguments must be, as the others */
typedef float V __attribute__((ext_vector_type(4)));
typedef int I __attribute__((ext_vector_type(4)));
typedef int H __attribute__((ext_vector_type(2)));
void f(V v, I i, H h, int n, float x, double d)
{
    (void)__builtin_elementwise_sin(n);
    (void)__builtin_elementwise_sin(i);
    (void)__builtin_elementwise_pow(x, d);
    (void)__builtin_elementwise_pow(v, x);
    (void)__builtin_elementwise_pow(x);
    (void)__builtin_elementwise_sin(x, x);
    (void)__builtin_elementwise_ldexp(x, d);
    (void)__builtin_elementwise_ldexp(v, h);
    (void)__builtin_elementwise_ldexp(v, n);
    (void)__builtin_elementwise_ldexp(x, i);
    (void)__builtin_elementwise_pdep(x, x);
    (void)__builtin_reduce_maximum(x);
}
template <class T> void g(T t)
{
    (void)__builtin_elementwise_sin(t);
}
void h()
{
    g(1.0f);
    g(1);
}
