/*% skip when=os:emscripten why=WebAssembly has no floating-point environment: one rounding mode, no exception flags (clang 23 prints the same) */
/* clang fp exceptions(strict): the code reads the floating-point environment, so that what a call
   may have changed is computed again. */
#pragma clang fp contract(off) exceptions(strict)
int printf(const char *, ...);
int fesetround(int);
#if defined(__x86_64__)
#define UPWARD 0x800
#else
#define UPWARD 0x400000
#endif
__attribute__((noinline)) void round_to(int mode) { fesetround(mode); }
/* the second quotient is not the first: another rounding mode is in force */
__attribute__((noinline)) double again(double x, double y)
{
    double a = x / y;
    round_to(UPWARD);
    double b = x / y;
    round_to(0);
    return b - a;
}
int main(void)
{
    printf("%d\n", again(1, 3) > 0);
    return 0;
}
