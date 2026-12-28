/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/* What an asm operand may be beside an integer in a general register: a flag output on arm64, "X", a
 * matching constraint by name, an integer or a pointer in a vector register, a variable bound to one
 * (arm64: it was in v16 instead, and nothing said so), a symbol by arm64's "S". */
typedef unsigned long u64;

int table[4] = {10, 20, 30, 40};

#if defined(__aarch64__) && !defined(__cplusplus)
/* vcc keeps x18 free always; nothing reads this */
register u64 platform __asm__("x18");
#endif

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

/* a variable's register is the operand's whichever file the constraint asks for */
__attribute__((noinline)) static int other_file(double d, int i)
{
#if defined(__aarch64__)
    register double v __asm__("d9") = d;
    register int g __asm__("w9") = i;
    __asm__("fadd %d0, %d0, d9" : "+r"(v));
    __asm__("add %w0, %w0, w9" : "+w"(g));
    __asm__("fadd %d0, %d0, d9" : "+wr"(v));
#else
    register double v __asm__("xmm3") = d;
    register int g __asm__("ecx") = i;
    __asm__("addsd %%xmm3, %0" : "+r"(v));
    __asm__("addl %%ecx, %0" : "+x"(g));
    __asm__("addsd %%xmm3, %0" : "+xr"(v));
#endif
    return (int)v + g;
}

/* two results, one of them an integer in a vector register */
__attribute__((noinline)) static long two_vectors(int a, long b)
{
    int x;
    long y;

#if defined(__aarch64__)
    __asm__("fmov %s0, %w2\n\tfmov %d1, %3" : "=&w"(x), "=w"(y) : "r"(a), "r"(b));
#else
    __asm__("movd %2, %0\n\tmovq %3, %1" : "=&x"(x), "=r"(y) : "r"(a), "r"(b));
#endif
    return x + y;
}

/* a comment after '#' is no constraint, whatever its letters */
__attribute__((noinline)) static u64 commented(u64 *p)
{
    u64 out;

#if defined(__aarch64__)
    __asm__("ldr %0, [%1]" : "=r#wx1"(out) : "r#w0"(p) : "memory");
#else
    __asm__("movq (%1), %0" : "=r#xa1"(out) : "r#fast0"(p) : "memory");
#endif
    return out;
}

/* a variable tied to an output by a name that has a register letter in it (clang reads the letter) */
__attribute__((noinline)) static long tied_by_name(long a)
{
    long y;

#if defined(__aarch64__)
    register long v __asm__("x9") = a;
    __asm__("add %0, %0, #1" : [xyval] "=r"(y) : "[xyval]"(v));
#else
    register long v __asm__("r9") = a;
    __asm__("incq %0" : [xyval] "=r"(y) : "[xyval]"(v));
#endif
    return y;
}

/* registers by GCC's numbers and with a "%", and a narrower constant tied to an output */
__attribute__((noinline)) static long numbered_clobbers(long a)
{
    long out;

#if defined(__aarch64__)
    __asm__("mov w3, wzr\n\tmov x4, xzr\n\tadd %0, %0, #2" : "=r"(out) : "0"(5) : "3", "%x4");
#else
    __asm__("xorl %%eax, %%eax\n\txorl %%edx, %%edx\n\taddq $2, %0" : "=r"(out) : "0"(5) : "0", "%rdx");
#endif
    return out + a;
}

/* memory of any size: an array of unknown bound (GCC manual 6.48.2.6), and "*", which hides no letter */
__attribute__((noinline)) static int unknown_bound(char *p, int *q)
{
#if defined(__aarch64__)
    __asm__("strb %w1, %0" : "=Q"(*(char(*)[])p) : "r"(7));
    __asm__("add %w0, %w0, #1" : "+r"(*q) : "m"(*(const char(*)[])p));
    __asm__("" : "+m"(*(char(*)[])p) : "*m"(*q));
#else
    __asm__("movb $7, %0" : "=m"(*(char(*)[])p));
    __asm__("incl %0" : "+m"(*q) : "m"(*(const char(*)[])p));
    __asm__("" : "+m"(*(char(*)[])p) : "*m"(*q));
#endif
    return *p + *q;
}

#if defined(__x86_64__)
/* a constant is in its range as a signed number of its type's width, as clang has it, or as it is */
__attribute__((noinline)) static unsigned narrow_constants(unsigned v)
{
    __asm__("andl %1, %0" : "+r"(v) : "K"(0xffffffffu));
    __asm__("addb %b1, %b0" : "+q"(v) : "N"((unsigned char)255));
    __asm__("" : : "L"(-1), "K"((unsigned char)255), "L"(0xffffffff), "I"(1 == 1));
    return v;
}

typedef long long wide_pair __attribute__((vector_size(16)));
typedef wide_pair unaligned_pair __attribute__((aligned(1)));

/* the same type but for its alignment */
__attribute__((noinline)) static long long unaligned_tie(const char *p)
{
    wide_pair made;

    __asm__("paddq %0, %0" : "=x"(made) : "0"(*(const unaligned_pair *)p));
    return made[1];
}
#endif

#if defined(__cplusplus)
enum class Scoped { Three = 3 };

__attribute__((noinline)) static int scoped(int v)
{
    Scoped made;

    __asm__("" : "=r"(made) : "0"(v));
    return made == Scoped::Three;
}
#endif

#if defined(__aarch64__)
/* memory for a pair, stored to and loaded */
__attribute__((noinline)) static u64 pair_memory(u64 a, u64 b)
{
    struct {
        u64 x[2];
    } m;
    u64 low, high;

    __asm__("stp %1, %2, %0" : "=Ump"(m) : "r"(a), "r"(b));
    __asm__("ldp %0, %1, %2" : "=r"(low), "=r"(high) : "Umq"(m));
    return low * 10 + high;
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
    if (other_file(1.5, 4) != 14)
        return 14;
    if (two_vectors(-3, 1l << 33) != (1l << 33) - 3)
        return 15;
    if (tied_by_name(41) != 42)
        return 18;
    if (numbered_clobbers(30) != 37)
        return 19;
    char bytes[24] = {0};
    int nine = 9;
    if (unknown_bound(bytes, &nine) != 17)
        return 20;
#if defined(__cplusplus)
    if (!scoped(3))
        return 21;
#endif
#if defined(__x86_64__)
    if (narrow_constants(0x205) != 0x204)
        return 22;
    bytes[9] = 4;
    if (unaligned_tie(bytes + 1) != 8)
        return 23;
#endif
    u64 seven = 7;
    if (commented(&seven) != 7)
        return 16;
#if defined(__x86_64__)
    if (xmm0(1.0) != ~0u)
        return 11;
#endif
#if defined(__aarch64__)
    if (pair_memory(4, 2) != 42)
        return 17;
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
