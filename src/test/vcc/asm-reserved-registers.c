/* Asm operands bound to registers the allocator may not hold: the lowering's
 * scratch (r10, r11; x16, x17), a realigned frame's base (r12), fp and lr.
 * Their values must not stay there past the asm, and a template that writes
 * the frame's register must not take the frame with it. */
typedef unsigned long u;

__attribute__((noinline)) static u next(u x) { return x + 1; }
__attribute__((noinline)) static void fill(u *p, u x)
{
    for (int i = 0; i < 8; i++)
        p[i] = x + i;
}

#if defined(__x86_64__)
#define SCRATCH "r11"
#define SCRATCH2 "r10"
#define FRAME "r12"
#define ADD5(OUT, IN) __asm__("leaq 5(%1), %0" : "=r"(OUT) : "r"(IN))
#elif defined(__aarch64__)
#define SCRATCH "x17"
#define SCRATCH2 "x16"
#define FRAME "x30"
#define ADD5(OUT, IN) __asm__("add %0, %1, #5" : "=r"(OUT) : "r"(IN))
#endif

#ifdef SCRATCH
/* an output used behind instructions that take the scratch registers */
__attribute__((noinline)) static u output(u x, u *p)
{
    register u r __asm__(SCRATCH);
    ADD5(r, x);
    u q = __atomic_fetch_add(p, x, __ATOMIC_SEQ_CST);
    return r + q + r / x * 100 + r % 4;
}

/* an input, then a constant the lowering makes through a scratch register */
__attribute__((noinline)) static u input(u x, double d)
{
    register u r __asm__(SCRATCH2) = x;
    double z;
#if defined(__x86_64__)
    __asm__("movq %1, %0\n\taddsd %2, %0" : "=&x"(z) : "r"(r), "x"(3.1234));
#else
    __asm__("fmov %d0, %1\n\tfadd %d0, %d0, %d2" : "=&w"(z) : "r"(r), "w"(3.1234));
#endif
    return (u)(z * d);
}

/* the frame's register as an output and as an input, with a local aligned
   past the stack */
__attribute__((noinline)) static u frame_output(u x)
{
    _Alignas(64) u a[8];
    fill(a, x);
    register u r __asm__(FRAME);
    ADD5(r, x);
    return next(a[1]) + a[7] + r * x;
}
__attribute__((noinline)) static u frame_input(u x)
{
    _Alignas(64) u a[8];
    u q;
    fill(a, x);
    register u r __asm__(FRAME) = x;
    ADD5(q, r);
    return next(a[1]) + a[7] + q + r;
}
#endif

#if defined(__x86_64__)
__attribute__((noinline)) static u constant_input(u x)
{
    register u r __asm__("r11") = 7;
    u q;
    __asm__("leaq (%1,%2), %0" : "=r"(q) : "r"(r), "r"(x));
    register u again __asm__("r11") = 7;
    u t = q / x;
    __asm__("addq %1, %0" : "+r"(t) : "r"(again));
    return t;
}
__attribute__((noinline)) static u frame_clobber(u x)
{
    _Alignas(64) u a[8];
    fill(a, x);
    __asm__("xorl %%r12d, %%r12d" : : : "r12", "cc");
    return a[1] + a[7];
}
/* ... on every way out of an asm goto */
__attribute__((noinline)) static u frame_goto(u x)
{
    _Alignas(64) u a[8];
    fill(a, x);
    __asm__ goto("xorl %%r12d, %%r12d\n\ttestq %0, %0\n\tjz %l[zero]"
                 : : "r"(x) : "r12", "cc" : zero);
    return a[1] + a[7];
zero:
    return a[3] * 100;
}
__attribute__((noinline)) static u goto_outputs(u x)
{
    _Alignas(64) u a[8];
    fill(a, x);
    register u r __asm__("r12");
    register u q __asm__("r11") = x;
    __asm__ goto("leaq 5(%2), %0\n\taddq $1, %1\n\ttestq %2, %2\n\tjz %l[zero]"
                 : "=&r"(r), "+&r"(q) : "r"(x) : "cc" : zero);
    return a[1] + a[7] + r * q;
zero:
    return a[3] * 100 + r + q;
}
#endif

#if defined(__aarch64__)
/* fp, in functions that need their frame record */
__attribute__((noinline)) static u fp_output(u x)
{
    register u r __asm__("x29");
    ADD5(r, x);
    return r + next(x) + r * x;
}
__attribute__((noinline)) static u fp_input(u x)
{
    volatile u kept[4];
    u q;
    kept[1] = x;
    register u r __asm__("x29") = x;
    ADD5(q, r);
    return q + next(x) + r * kept[1];
}
#endif

int main(void)
{
#ifdef SCRATCH
    u word = 7;
    if (output(10, &word) != 10 + 5 + 7 + 100 + 3 || word != 17)
        return 1;
    if (input(0x4000000000000000, 10) != 51)
        return 2;
    if (frame_output(10) != 12 + 17 + 150)
        return 3;
    if (frame_input(10) != 12 + 17 + 15 + 10)
        return 4;
#endif
#if defined(__x86_64__)
    if (constant_input(7) != 2 + 7)
        return 5;
    if (frame_clobber(10) != 11 + 17)
        return 6;
    if (frame_goto(0) != 300 || frame_goto(4) != 16)
        return 7;
    if (goto_outputs(0) != 306 || goto_outputs(4) != 61)
        return 8;
#elif defined(__aarch64__)
    if (fp_output(10) != 15 + 11 + 150)
        return 5;
    if (fp_input(10) != 15 + 11 + 100)
        return 6;
#endif
    return 0;
}
