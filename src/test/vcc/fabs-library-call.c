/* fabs and fabsf of the C library as one instruction: negative zero, NaN,
 * infinity, values */
int printf(const char *, ...);
double fabs(double);
float fabsf(float);
__attribute__((noinline)) float f(float x) { return fabsf(x); }
__attribute__((noinline)) double d(double x) { return fabs(x); }
int main(void)
{
    volatile float z = -0.0f;
    float values[] = {-3.5f, 3.5f, -1.0f / 3.0f, z, 0.0f, -1e30f, 1e-40f};
    for (unsigned i = 0; i < sizeof values / sizeof *values; i++)
        printf("%g %g %d %d\n", (double)f(values[i]), d((double)values[i]),
               __builtin_signbit(f(values[i])), __builtin_signbit(d(values[i])));
    volatile double inf = 1e308;
    inf = inf * 10;
    printf("%g %g %d\n", f((float)-inf), d(-inf), __builtin_isnan(f(0.0f / z)));
    return 0;
}
