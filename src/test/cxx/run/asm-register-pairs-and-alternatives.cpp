//% skip when=os:windows why=its operands are longs of 64 bits and long doubles of the x87, which clang refuses there too
/* cxx-run-requires: cpu=x86_64 */
// [ext:gnu_asm_statements] operands of x86-64 that take more than one register's choice: the x87 stack, rdx:rax,
// constraints of several alternatives chosen together, and more operands than there are registers
extern "C" void abort();

static long double square_root(long double x)
{
    long double r;
    asm("fsqrt" : "=t"(r) : "0"(x));
    return r;
}

static long double remainder_of(long double x, long double y)
{
    long double r;
    asm("fprem" : "=t"(r) : "0"(x), "u"(y));
    return r;
}

static unsigned __int128 product(unsigned long a, unsigned long b)
{
    unsigned __int128 r;
    asm("mulq %2" : "=A"(r) : "a"(a), "rm"(b) : "cc");
    return r;
}

static long moved(long from)
{
    long to, in_memory = from;
    asm("movq %1, %0" : "=r,m"(to) : "m,r"(in_memory));
    return to;
}

__attribute__((noinline)) static long sum(long a, long b, long c, long d, long e, long f, long g, long h)
{
    long r;
    asm("movq %1, %0\n\taddq %2, %0\n\taddq %3, %0\n\taddq %4, %0\n\taddq %5, %0\n\taddq %6, %0\n\taddq %7, %0\n\t"
        "addq %8, %0"
        : "=&r"(r)
        : "rm"(a), "rm"(b), "rm"(c), "rm"(d), "rm"(e), "rm"(f), "rm"(g), "rm"(h)
        : "cc", "rbx", "r13", "r14", "r15");
    return r;
}

int main()
{
    if (square_root(81) != 9 || remainder_of(17, 5) != 2)
        abort();
    if (product(~0UL, 3) != static_cast<unsigned __int128>(~0UL) * 3)
        abort();
    if (moved(42) != 42)
        abort();
    if (sum(1, 2, 4, 8, 16, 32, 64, 128) != 255)
        abort();
}
