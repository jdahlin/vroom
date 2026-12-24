/* A vector of one value twice, in which one lane is then another vector's lane of the same place. */
extern "C" int printf(const char *, ...);
typedef double D2 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));

[[gnu::noinline]] D2 low(D2 a, double b)
{
    D2 r = {b, b};
    r[0] = a[0];
    return r;
}
[[gnu::noinline]] D2 high(D2 a, double b)
{
    D2 r = {b, b};
    r[1] = a[1];
    return r;
}
[[gnu::noinline]] F4 three(F4 a, float b)
{
    F4 r = {b, b, b, b};
    r[0] = a[0], r[1] = a[1], r[2] = a[2];
    return r;
}
/* all the lanes put back: the vector itself */
[[gnu::noinline]] D2 both(D2 a, double b)
{
    D2 r = {b, b};
    r[0] = a[0], r[1] = a[1];
    return r;
}
/* the lanes an initializer leaves out are 0 (a splat of 0 with lanes put in) */
[[gnu::noinline]] D2 low_and_zero(D2 a)
{
    D2 r = {a[0]};
    return r;
}
[[gnu::noinline]] F4 low_and_zeros(F4 a)
{
    F4 r = {a[0], a[1]};
    return r;
}
int main()
{
    const D2 a = {1, 2}, l = low(a, 5), h = high(a, 5), w = both(a, 5);
    const F4 t = three(F4{1, 2, 3, 4}, 9);
    printf("%g %g|%g %g|%g %g|%g %g %g %g\n", l[0], l[1], h[0], h[1], w[0], w[1],
           (double)t[0], (double)t[1], (double)t[2], (double)t[3]);
    const D2 z = low_and_zero(a);
    const F4 y = low_and_zeros(F4{1, 2, 3, 4});
    printf("%g %g|%g %g %g %g\n", z[0], z[1], (double)y[0], (double)y[1],
           (double)y[2], (double)y[3]);
}
