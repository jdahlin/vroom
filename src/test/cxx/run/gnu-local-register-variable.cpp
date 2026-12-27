//% flags -std=c++98 -Wno-deprecated-register
// A local register variable used as an asm operand is in its register
// (GCC manual 6.48.5.2): the template reads the register by name.
// (long long: 64 bits on Windows too)
static long long through_register(long long a)
{
    long long out;
#if defined(__aarch64__)
    register long long in __asm__("x5") = a;
    __asm__("mov %0, x5" : "=r"(out) : "r"(in));
#elif defined(__x86_64__)
    register long long in __asm__("rsi") = a;
    __asm__("movq %%rsi, %0" : "=r"(out) : "r"(in));
#else
    out = a;
#endif
    return out;
}

static long long into_register(long long a)
{
#if defined(__aarch64__)
    register long long out __asm__("x9");
    __asm__("add x9, %1, #1" : "=r"(out) : "r"(a));
#elif defined(__x86_64__)
    register long long out __asm__("rcx");
    __asm__("leaq 1(%1), %%rcx" : "=r"(out) : "r"(a));
#else
    long long out = a + 1;
#endif
    return out;
}

int main()
{
    if (through_register(41) != 41)
        return 1;
    return into_register(6) != 7;
}
