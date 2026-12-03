/* Inline assembly with operands through VIR (arm64): register, memory,
   immediate and zero operands, in-out, early-clobber and tied outputs,
   several outputs, register variables, clobbers that hold live values,
   operand modifiers and symbolic names. */
#include <stdio.h>

#define NI __attribute__((noinline))

#if defined(__aarch64__)
static long g_data[4] = {10, 20, 30, 40};

NI long add_regs(long a, long b)
{
    long r;
    __asm__("add %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}
NI int add_w(int a, int b)
{
    int r;
    __asm__("add %w0, %w1, %w2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}
NI long inout(long a)
{
    __asm__("add %0, %0, #5" : "+r"(a));
    return a;
}
NI long tied(long a)
{
    long r;
    __asm__("lsl %0, %0, #2" : "=r"(r) : "0"(a));
    return r;
}
NI long early(long a, long b)
{
    long r;
    __asm__("mov %0, #1\n\tadd %0, %0, %1\n\tadd %0, %0, %2"
            : "=&r"(r)
            : "r"(a), "r"(b));
    return r;
}
NI long two_outputs(long a, long *hi)
{
    long lo, h;
    __asm__("lsr %1, %2, #32\n\tand %0, %2, #0xffffffff"
            : "=r"(lo), "=r"(h)
            : "r"(a));
    *hi = h;
    return lo;
}
NI long three_outputs(long a, long b, long c)
{
    long x, y, z;
    __asm__("add %0, %3, #1\n\tadd %1, %4, #2\n\tadd %2, %5, #3"
            : "=r"(x), "=r"(y), "=r"(z)
            : "r"(a), "r"(b), "r"(c));
    return x * 100 + y * 10 + z;
}
NI long memory_in(long *p)
{
    long r;
    __asm__("ldr %0, %1" : "=r"(r) : "m"(*p));
    return r;
}
NI void memory_out(long *p, long v)
{
    __asm__("str %1, %0" : "=m"(*p) : "r"(v));
}
NI long memory_q(long *p)
{
    long r;
    __asm__("ldr %0, %1" : "=r"(r) : "Q"(*p));
    return r;
}
NI long memory_inout(long v)
{
    long local = v;
    __asm__("ldr x9, %0\n\tadd x9, x9, #7\n\tstr x9, %0" : "+m"(local) : : "x9");
    return local;
}
NI long imm(long a)
{
    long r;
    __asm__("add %0, %1, %2" : "=r"(r) : "r"(a), "I"(4095));
    return r;
}
NI long imm_i_n(long a)
{
    long r;
    __asm__("add %0, %1, #%c2\n\tsub %0, %0, #%3" : "=r"(r) : "r"(a), "i"(100), "n"(1));
    return r;
}
NI unsigned logical_imm(unsigned a)
{
    unsigned r;
    __asm__("and %w0, %w1, %2" : "=r"(r) : "r"(a), "K"(0xff00));
    return r;
}
NI long zero_reg(long *p)
{
    __asm__("str %x1, %0" : "=m"(*p) : "rZ"(0L));
    return *p;
}
NI long named(long a, long b)
{
    long r;
    __asm__("sub %[out], %[left], %[right]"
            : [out] "=r"(r)
            : [left] "r"(a), [right] "r"(b));
    return r;
}
NI long address_mod(long *p)
{
    long r;
    __asm__("ldr %0, %a1" : "=r"(r) : "r"(p));
    return r;
}
NI long symbol_imm(void)
{
    long r;
    __asm__("adrp %0, %1\n\tadd %0, %0, :lo12:%1\n\tldr %0, [%0, #8]"
            : "=r"(r)
            : "i"(g_data));
    return r;
}
/* a value live across an asm that clobbers the registers it would be in */
NI long clobbers(long a, long b, long c)
{
    long r;
    __asm__("mov x0, #1\n\tmov x1, #2\n\tmov x2, #3\n\tmov x19, #4\n\t"
            "mov x20, #5\n\tadd %0, x0, x19"
            : "=r"(r)
            :
            : "x0", "x1", "x2", "x19", "x20", "cc");
    return r + a * 1000 + b * 100 + c * 10;
}
NI long syscall_like(long a, long b, long c)
{
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x8 __asm__("x8") = c;
    __asm__("add x0, x0, x1\n\tadd x0, x0, x8" : "+r"(x0) : "r"(x1), "r"(x8));
    return x0;
}
NI long fixed_out(long a)
{
    register long out __asm__("x3");
    __asm__("add x3, %1, #9" : "=r"(out) : "r"(a));
    return out;
}
NI long loop(long n)
{
    long s = 0;
    for (long i = 0; i < n; i++)
        __asm__("add %0, %0, %1" : "+r"(s) : "r"(i));
    return s;
}
NI long memory_clobber(long *p)
{
    *p = 5;
    __asm__ volatile("" : : : "memory");
    long v = *p;
    __asm__ volatile("str xzr, [%0]" : : "r"(p) : "memory");
    return v * 10 + *p;
}
NI int mixed_widths(char c, short s, unsigned char u)
{
    int r;
    __asm__("add %w0, %w1, %w2\n\tadd %w0, %w0, %w3" : "=r"(r) : "r"(c), "r"(s), "r"(u));
    return r;
}
NI void *pointer(void *p)
{
    void *r;
    __asm__("add %0, %1, #16" : "=r"(r) : "r"(p));
    return r;
}
NI int unique(void)
{
    int r;
    __asm__("mov %w0, #3\n\tcbz %w0, .Lu%=\n\tadd %w0, %w0, #1\n.Lu%=:" : "=r"(r));
    return r;
}
#endif

int main(void)
{
#if defined(__aarch64__)
    long hi = 0, m = 0;
    long arr[2] = {77, 88};
    printf("%ld %d %ld %ld %ld\n", add_regs(3, 4), add_w(-5, 2), inout(10),
           tied(3), early(10, 20));
    printf("%ld %ld %ld\n", two_outputs(0x1234567890L, &hi), hi,
           three_outputs(1, 2, 3));
    printf("%ld %ld\n", memory_in(&arr[1]), memory_q(&arr[0]));
    memory_out(&m, 42);
    printf("%ld %ld\n", m, memory_inout(5));
    printf("%ld %ld %u %ld\n", imm(1), imm_i_n(1), logical_imm(0x1234),
           zero_reg(&m));
    printf("%ld %ld %ld\n", named(50, 8), address_mod(&arr[1]), symbol_imm());
    printf("%ld %ld %ld\n", clobbers(1, 2, 3), syscall_like(1, 2, 3),
           fixed_out(1));
    printf("%ld %ld %d\n", loop(10), memory_clobber(&m), mixed_widths(5, 6, 255));
    printf("%d %d\n", (int)((char *)pointer(arr) - (char *)arr), unique());
#endif
    return 0;
}
