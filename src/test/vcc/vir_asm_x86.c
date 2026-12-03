/* x86-64 inline asm through VIR: register, fixed-register, memory and
   immediate operands, "+", "=&", matching constraints, register variables,
   clobbers, modifiers, %[name], xmm operands, asm goto with outputs,
   constraint alternatives and flag outputs
   (an x86-64 test: other targets return 0 at once) */
#include <stdio.h>

#if defined(__x86_64__)
__attribute__((noinline)) int add(int a, int b)
{
    int r;
    __asm__("leal (%1,%2), %0" : "=r"(r) : "r"(a), "r"(b));
    return r;
}

__attribute__((noinline)) long inc(long x)
{
    __asm__("incq %0" : "+r"(x));
    return x;
}

__attribute__((noinline)) unsigned long fixed(unsigned a, unsigned c)
{
    unsigned lo, hi;
    __asm__("movl %2, %0\n\tmovl %3, %1" : "=a"(lo), "=d"(hi) : "c"(a), "S"(c));
    return ((unsigned long)hi << 32) | lo;
}

__attribute__((noinline)) int mem(int *p)
{
    __asm__("addl $5, %0" : "+m"(*p));
    return *p;
}

__attribute__((noinline)) int imm(int x)
{
    __asm__("addl %1, %0" : "+r"(x) : "i"(7));
    __asm__("shll %1, %0" : "+r"(x) : "I"(2));
    return x;
}

__attribute__((noinline)) int tied(int x)
{
    int r;
    __asm__("addl $3, %0" : "=r"(r) : "0"(x));
    return r;
}

__attribute__((noinline)) int early(int a, int b)
{
    int r;
    __asm__("movl %1, %0\n\taddl %2, %0" : "=&r"(r) : "r"(a), "r"(b));
    return r;
}

__attribute__((noinline)) int named(int a, int b)
{
    __asm__("subl %[b], %[a]" : [a] "+r"(a) : [b] "r"(b));
    return a;
}

__attribute__((noinline)) int modifiers(long x)
{
    unsigned char lo;
    __asm__("movb %b1, %0" : "=q"(lo) : "r"(x));
    return lo;
}

__attribute__((noinline)) long regvar(long x)
{
    register long r __asm__("r9") = x;
    __asm__("addq $1, %%r9" : "+r"(r));
    return r;
}

__attribute__((noinline)) int clobbers(int x)
{
    __asm__ volatile("movl $1, %%ebx\n\tmovl $2, %%r12d\n\tmovl $3, %%ecx"
                     :
                     :
                     : "rbx", "r12", "rcx", "memory", "cc");
    return x + 1;
}

__attribute__((noinline)) double root(double d)
{
    double r;
    __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(d));
    return r;
}

__attribute__((noinline)) int zero(int x)
{
    asm goto("testl %0, %0\n\tjz %l1" : : "r"(x) : "cc" : z);
    return 1;
z:
    return 0;
}

__attribute__((noinline)) int goto_out(int x)
{
    int y;
    asm goto("movl %1, %0\n\taddl $1, %0\n\tcmpl $5, %0\n\tje %l2"
             : "=r"(y)
             : "r"(x)
             : "cc"
             : five);
    return y * 2;
five:
    return y + 100;
}

__attribute__((noinline)) int alternatives(int x)
{
    int r;
    __asm__("movl %1, %0" : "=r,r"(r) : "m,r"(x));
    __asm__("addl $2, %0" : "+&a,&r"(r) : : "cc");
    return r;
}

__attribute__((noinline)) int flag(unsigned a, unsigned b)
{
    _Bool below;
    __asm__("cmpl %2, %1" : "=@ccb"(below) : "r"(a), "r"(b));
    return below;
}

int main(void)
{
    int m = 10;
    int fail = 0;

    fail |= add(2, 3) != 5;
    fail |= inc(41) != 42;
    fail |= fixed(7, 9) != ((9ul << 32) | 7);
    fail |= mem(&m) != 15;
    fail |= imm(1) != 32;
    fail |= tied(4) != 7;
    fail |= early(10, 20) != 30;
    fail |= named(10, 3) != 7;
    fail |= modifiers(0x1234) != 0x34;
    fail |= regvar(5) != 6;
    fail |= clobbers(1) != 2;
    fail |= root(16.0) != 4.0;
    fail |= zero(0) != 0 || zero(3) != 1;
    fail |= goto_out(4) != 105 || goto_out(1) != 4;
    fail |= alternatives(5) != 7;
    fail |= flag(1, 2) != 1 || flag(3, 2) != 0;
    printf("%d\n", fail);
    return fail;
}
#else
int main(void)
{
    printf("0\n");
    return 0;
}
#endif
