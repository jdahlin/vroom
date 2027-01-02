/* The address an "i" operand gets from an inlined function's parameter, in front of the symbol: no pass but the last
   check makes one constant of it. */
static long values[3] = {1, 2, 3};

static inline __attribute__((always_inline)) long *address(long *const p)
{
#if defined(__x86_64__) && defined(__linux__) && defined(__OPTIMIZE__)
    long *at;
    __asm__("leaq %c1(%%rip), %0" : "=r"(at) : "i"(p));
    return at;
#else
    return p;
#endif
}

int main(void)
{
    return address(values - 2) + 2 != values;
}
