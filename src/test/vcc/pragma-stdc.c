/*% skip when=os:emscripten why=WebAssembly has no floating-point environment: one rounding mode, no exception flags (clang 23 prints the same) */
/* #pragma STDC FP_CONTRACT and FENV_ACCESS (C11 7.12.2, 7.6.1): the first says whether
   a * b + c may be one operation, the second that the code reads the floating-point
   environment, so that what is computed under a rounding mode is not folded before.
   Each holds to the end of the compound statement, or of the file, it is in. */
int printf(const char *, ...);
#if defined(__x86_64__)
#define UPWARD 0x800
#define DOWNWARD 0x400
#else
#define UPWARD 0x400000
#define DOWNWARD 0x800000
#endif
int fesetround(int);
int fetestexcept(int);
int feclearexcept(int);
#define ALL 0x3d
#define NI __attribute__((noinline))

/* rounded, the product of 1 + 2^-30 and 1 - 2^-30 is 1, and the sum 0 */
NI double in_function(double a, double b, double c)
{
#pragma STDC FP_CONTRACT OFF
    return a * b + c;
}
NI double in_block(double a, double b, double c)
{
    {
#pragma STDC FP_CONTRACT OFF
        c += a * b;
    }
    return c;
}
#pragma STDC FP_CONTRACT OFF
NI double in_file(double a, double b, double c) { return c - a * b; }
static inline double copied(double a, double b, double c) { return a * b + c; }
#pragma STDC FP_CONTRACT DEFAULT
NI double from_copy(double a, double b, double c) { return copied(a, b, c); }

NI double third(void)
{
#pragma STDC FENV_ACCESS ON
    return 1.0 / 3.0;
}
NI float tenth(void)
{
#pragma STDC FENV_ACCESS ON
    return 0.1;
}
NI float converted(void)
{
#pragma STDC FENV_ACCESS ON
    return 16777217;
}
static double inlined(double a)
{
#pragma STDC FENV_ACCESS ON
    return a / 3.0;
}
NI double not_inlined(void) { return inlined(1.0); }
NI void unused(double a)
{
#pragma STDC FENV_ACCESS ON
    a / 3.0;
}
/* initialized before the program runs, in the default environment (7.6.1p2's example) */
NI double constant(void)
{
#pragma STDC FENV_ACCESS ON
    static double x = 1.0 / 3.0;
    return x;
}

int main(void)
{
    double a = 1 + 0x1p-30, b = 1 - 0x1p-30, up, down, still;
    float tup, tdown, cup, cdown;

    printf("%g %g %g %g\n", in_function(a, b, -1), in_block(a, b, -1),
           in_file(a, b, 1), from_copy(a, b, -1));
    fesetround(UPWARD);
    up = third(), tup = tenth(), cup = converted(), still = constant();
    double iup = not_inlined();
    fesetround(DOWNWARD);
    down = third(), tdown = tenth(), cdown = converted();
    double idown = not_inlined();
    fesetround(0);
    printf("%d %d %d %d\n", up > down, tup > tdown, cup > cdown, iup > idown);
    printf("%d\n", still == 1.0 / 3.0);
    feclearexcept(ALL);
    unused(1.0);
    printf("%d\n", fetestexcept(ALL) != 0);
    return 0;
}
