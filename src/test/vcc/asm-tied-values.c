/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/* A tied input ("0") that is a struct, a union, a float or an __int128 is in
   its output's register by value; "X" and "g" of a value in no register are
   its bytes in memory. */
typedef __int128 wide;

struct Pair {
    int a, b;
};
struct Byte {
    char a;
};
union Bits {
    long l;
    double d;
};

#if defined(__aarch64__)
#define WIDE "=r"
#define LOAD32 "ldr %w0, %1"
#define LOAD64 "ldr %0, %1"
#else
#define WIDE "=A"
#define LOAD32 "movl %1, %0"
#define LOAD64 "movq %1, %0"
#endif

__attribute__((noinline)) static struct Pair pair(struct Pair i)
{
    struct Pair o;

    __asm__("" : "=r"(o) : "0"(i));
    return o;
}

__attribute__((noinline)) static struct Pair pair_of_two(const struct Pair *p)
{
    struct Pair o;
    long other;

    __asm__("" : "=&r"(other), "=&r"(o) : "0"(1L), "1"(*p));
    return o;
}

__attribute__((noinline)) static struct Byte byte(struct Byte i)
{
    struct Byte o;

    __asm__("" : "=r"(o) : "0"(i));
    return o;
}

__attribute__((noinline)) static double bits(double d)
{
    union Bits i, o;

    i.d = d;
    __asm__("" : "=r"(o) : "0"(i));
    return o.d;
}

__attribute__((noinline)) static float number(float f)
{
    float o;

    __asm__("" : "=r"(o) : "0"(f));
    return o;
}

#if !defined(__cplusplus)
__attribute__((noinline)) static struct Pair jump(struct Pair i)
{
    struct Pair o;

    __asm__ goto("" : "=r"(o) : "0"(i) : : out);
    return o;
out:
    o.a = 0;
    return o;
}

/* the pair's own registers, whatever others the statement uses */
__attribute__((noinline)) static wide both(wide i, long x)
{
    wide o;
    long y;

#if defined(__aarch64__)
    __asm__("add %1, %3, #1" : WIDE(o), "=&r"(y) : "0"(i), "r"(x));
#else
    __asm__("leaq 1(%3), %1" : WIDE(o), "=&r"(y) : "0"(i), "r"(x));
#endif
    return o + y;
}

__attribute__((noinline)) static wide of_value(wide i)
{
    wide o;

    __asm__("" : WIDE(o) : "0"(i + 1));
    return o;
}

/* (the high half is unspecified) */
__attribute__((noinline)) static long of_narrow(long l, int n)
{
    wide a, b;

    __asm__("" : WIDE(a) : "0"(l));
    __asm__("" : WIDE(b) : "0"(n));
    return (long)a + (int)b;
}

__attribute__((noinline)) static long low_half(wide i)
{
    long o;

    __asm__("" : "=r"(o) : "0"(i));
    return o;
}

/* outputs of 4 and fewer bytes: the low ones */
__attribute__((noinline)) static int low_bytes(wide i)
{
    int o;
    short s;
    unsigned char c;
    struct Byte b;
    int k;
    void *p;

    __asm__("" : "=r"(o) : "0"(i));
    __asm__("" : "=r"(s) : "0"(i));
    __asm__("" : "=r"(c) : "0"(i));
    __asm__("" : "=r"(b) : "0"(i));
    __asm__("" : "=r"(k) : "0"(((wide)1 << 64) | 9));
    __asm__("" : "=r"(p) : "0"(i));
    return o == 0x01020384 && s == 0x0384 && c == 0x84 &&
           (unsigned char)b.a == 0x84 && k == 9 &&
           p == (void *)0x501020384;
}
#endif

__attribute__((noinline)) static int in_memory(void)
{
    int second;
    long long low; /* (a long is 32 bits on Windows) */

#if defined(__cplusplus)
    __asm__(LOAD32 : "=r"(second) : "X"(Pair{5, 6}));
#else
    __asm__(LOAD32 : "=r"(second) : "X"((struct Pair){5, 6}));
#endif
    __asm__(LOAD64 : "=r"(low) : "X"((wide)7));
    return second * 10 + (int)low;
}

/* a constant bool that is true is 1 (clang refuses it for "I"; it was -1) */
__attribute__((noinline)) static int truth(int v)
{
#if defined(__aarch64__)
    __asm__("add %w0, %w0, %1" : "+r"(v) : "I"(1 == 1));
#elif defined(__cplusplus)
    __asm__("addl %1, %0" : "+r"(v) : "I"(1 == 1));
#else
    __asm__("addl %1, %0" : "+r"(v) : "I"((_Bool)1));
#endif
    return v;
}

int main(void)
{
    struct Pair p = {5, -6};
    struct Byte c = {'x'};
    const wide big = ((wide)3 << 64) | 4;

    p = pair(p);
    if (p.a != 5 || p.b != -6)
        return 1;
    p = pair_of_two(&p);
    if (p.a != 5 || p.b != -6)
        return 2;
    if (byte(c).a != 'x')
        return 3;
    if (bits(2.5) != 2.5)
        return 4;
    if (number(1.5f) != 1.5f)
        return 5;
#if !defined(__cplusplus)
    p = jump(p);
    if (p.a != 5 || p.b != -6)
        return 6;
    if (both(big, 9) != big + 10)
        return 7;
    if (of_value(big) != big + 1)
        return 8;
    if (of_narrow(-30, -4) != -34)
        return 9;
    if (low_half(big) != 4)
        return 10;
    if (!low_bytes(((wide)7 << 64) | 0x501020384))
        return 13;
#endif
    if (in_memory() != 57)
        return 11;
    if (truth(41) != 42)
        return 12;
    return 0;
}
