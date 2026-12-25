/* What an asm operand may be beside an integer in a general register: a flag output on arm64, "X", a
 * matching constraint by name, an integer or a pointer in a vector register, a variable bound to one
 * (arm64: it was in v16 instead, and nothing said so), a symbol by arm64's "S". */
typedef unsigned long u64;

int table[4] = {10, 20, 30, 40};

__attribute__((noinline)) static int below(unsigned a, unsigned b)
{
    int flag;

#if defined(__aarch64__)
    __asm__("cmp %w1, %w2" : "=@cclo"(flag) : "r"(a), "r"(b));
#else
    __asm__("cmpl %2, %1" : "=@ccb"(flag) : "r"(a), "r"(b));
#endif
    return flag;
}

/* two flags of one comparison, one of them wider than its register's 32 bits */
__attribute__((noinline)) static u64 two_flags(long a, long b)
{
    u64 equal = ~0ul;
    char less;

#if defined(__aarch64__)
    __asm__("cmp %2, %3" : "=@cceq"(equal), "=@cclt"(less) : "r"(a), "r"(b));
#else
    __asm__("cmpq %3, %2" : "=@ccz"(equal), "=@ccl"(less) : "r"(a), "r"(b));
#endif
    return equal * 2 + less;
}

__attribute__((noinline)) static u64 named(u64 v)
{
    u64 out;

#if defined(__aarch64__)
    __asm__("add %[data], %[data], #5" : [data] "=r"(out) : "[data]"(v));
#else
    __asm__("addq $5, %[data]" : [data] "=r"(out) : "[data]"(v));
#endif
    return out;
}

__attribute__((noinline)) static u64 any(u64 v, double d)
{
    u64 out, five, bits;

#if defined(__aarch64__)
    __asm__("mov %0, %1" : "=X"(out) : "X"(v));
    __asm__("mov %0, %1" : "=r"(five) : "X"(5));
    __asm__("fmov %0, %d1" : "=r"(bits) : "X"(d));
#else
    __asm__("movq %1, %0" : "=X"(out) : "X"(v));
    __asm__("movq %1, %0" : "=r"(five) : "X"(5));
    __asm__("movq %1, %0" : "=r"(bits) : "X"(d));
#endif
    return out + five + (bits >> 62);
}

__attribute__((noinline)) static u64 in_vectors(u64 v, int w, int *p)
{
    u64 a;
    int b, *q;

#if defined(__aarch64__)
    __asm__("add %d0, %d1, %d1" : "=w"(a) : "w"(v));
    __asm__("add %0.2s, %1.2s, %1.2s" : "=w"(b) : "w"(w));
    __asm__("fmov %d0, %d1" : "=w"(q) : "w"(p));
#else
    __asm__("movaps %1, %0\n\tpaddq %1, %0" : "=&x"(a) : "x"(v));
    __asm__("movaps %1, %0\n\tpaddd %1, %0" : "=&x"(b) : "x"(w));
    __asm__("movaps %1, %0" : "=x"(q) : "x"(p));
#endif
    return a + (u64)b + (u64)*q;
}

/* the template names the registers itself */
__attribute__((noinline)) static double bound(double x, double y)
{
#if defined(__aarch64__)
    register double a __asm__("d9") = x;
    register double b __asm__("v3") = y;
    register double r __asm__("d10");

    __asm__("fsub d10, d9, d3" : "=w"(r) : "w"(a), "w"(b));
#else
    register double a __asm__("xmm9") = x;
    register double b __asm__("xmm3") = y;
    register double r __asm__("xmm10");

    __asm__("movapd %%xmm9, %%xmm10\n\tsubsd %%xmm3, %%xmm10" : "=x"(r) : "x"(a), "x"(b));
#endif
    return r;
}

/* "10" was read as its last digit, "0" */
__attribute__((noinline)) static int eleventh(int v)
{
    int a, b, c, d, e, f, g, h, i, j, k;

    __asm__("" : "=r"(a), "=r"(b), "=r"(c), "=r"(d), "=r"(e), "=r"(f), "=r"(g), "=r"(h), "=r"(i),
            "=r"(j), "=r"(k) : "10"(v), "0"(1));
    return a * 1000 + k;
}

struct quad {
    char skipped[3], last;
};

/* an "n" that is a number, though a pointer, and a "p" */
__attribute__((noinline)) static u64 offset(void)
{
    u64 r;

#if defined(__aarch64__)
    __asm__("mov %0, %1" : "=r"(r) : "n"(&((struct quad *)0)->last));
#else
    __asm__("movq %1, %0" : "=r"(r) : "n"(&((struct quad *)0)->last));
#endif
#if defined(__aarch64__)
    int v;
    __asm__("ldr %w0, %a1" : "=r"(v) : "p"(&table[r]));
#else
    int v;
    __asm__("movl %a1, %0" : "=r"(v) : "p"(&table[r]));
#endif
    return r + (u64)v;
}

#if defined(__x86_64__)
typedef unsigned v4 __attribute__((vector_size(16)));

/* "Yz" is xmm0, whatever came before it */
__attribute__((noinline)) static unsigned xmm0(double other)
{
    v4 ones;

    __asm__("pcmpeqd %%xmm0, %%xmm0" : "=Yz"(ones) : "x"(other));
    return ones[3];
}
#endif

#if defined(__aarch64__) && !defined(__cplusplus)
/* the template names the registers itself (C++ has no operand in a pair) */
__attribute__((noinline)) static u64 sum_of_pair(unsigned __int128 v)
{
    register unsigned __int128 pair __asm__("x4") = v;
    u64 r;

    __asm__("add %0, x4, x5" : "=r"(r) : "r"(pair));
    return r;
}

#endif

#if defined(__aarch64__)
/* one of w8-w11 and one of w12-w15 */
__attribute__((noinline)) static u64 groups(u64 a, u64 b)
{
    u64 r;

    __asm__("add %0, %1, %2" : "=r"(r) : "Uci"(a), "Ucj"(b));
    return r;
}

__attribute__((noinline)) static int symbol(void)
{
    int *p;

    __asm__("adrp %0, %1\n\tadd %0, %0, :lo12:%1" : "=r"(p) : "S"(&table[2]));
    return *p;
}

__attribute__((noinline)) static unsigned __int128 wide(unsigned __int128 v)
{
    unsigned __int128 r;

    __asm__("add %0.2d, %1.2d, %1.2d" : "=w"(r) : "w"(v));
    return r;
}
#endif

int main(void)
{
    if (below(1, 2) != 1 || below(2, 1) != 0)
        return 1;
    if (two_flags(-1, 1) != 1 || two_flags(4, 4) != 2 || two_flags(5, 4) != 0)
        return 2;
    if (named(7) != 12)
        return 3;
    if (any(100, 2.0) != 106)
        return 4;
    if (in_vectors(1ul << 40, 21, &table[1]) != (1ul << 41) + 62)
        return 5;
    if (bound(5.0, 1.5) != 3.5)
        return 6;
    if (eleventh(7) != 1007)
        return 9;
    if (offset() != 43)
        return 10;
#if defined(__x86_64__)
    if (xmm0(1.0) != ~0u)
        return 11;
#endif
#if defined(__aarch64__)
#if !defined(__cplusplus)
    if (sum_of_pair((unsigned __int128)3 << 64 | 4) != 7)
        return 12;
#endif
    if (groups(5, 6) != 11)
        return 13;
    if (symbol() != 30)
        return 7;
    unsigned __int128 w = wide((unsigned __int128)3 << 64 | 4);
    if ((u64)w != 8 || (u64)(w >> 64) != 6)
        return 8;
#endif
    return 0;
}
