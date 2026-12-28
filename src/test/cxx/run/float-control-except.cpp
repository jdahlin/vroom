//% skip when=os:emscripten why=WebAssembly has no floating-point environment
// [impl.clang] float_control(except, on): the code reads the floating-point environment, so that
// what a call may have changed is computed again; it says nothing of a constant's value.
#pragma float_control(except, on)
extern "C" int printf(const char *, ...);
extern "C" int fesetround(int);
static_assert(1.0 / 4.0 == 0.25);
#if defined(_WIN32)
#define UPWARD 0x200
#elif defined(__x86_64__)
#define UPWARD 0x800
#else
#define UPWARD 0x400000
#endif
__attribute__((noinline)) void round_to(int mode) { fesetround(mode); }
// the second quotient is not the first: another rounding mode is in force
__attribute__((noinline)) double again(double x, double y)
{
    double a = x / y;
    round_to(UPWARD);
    double b = x / y;
    round_to(0);
    return b - a;
}
int main()
{
    printf("%d\n", again(1, 3) > 0);
    return 0;
}
