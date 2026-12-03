/* vcc-skip-vflags: -fno-vir (the direct emitter has no floating-point asm operands) */
/* Inline assembly with vector-register operands ("w", "x", "y") through
   VIR (arm64): float and double scalars, 16-byte vectors, in-out and tied
   operands, modifiers (%s, %d, %q, plain v), values live across a clobber
   of vector registers. */
#include <stdio.h>

#define NI __attribute__((noinline))

#if defined(__aarch64__)
typedef float v4sf __attribute__((vector_size(16)));
typedef int v4si __attribute__((vector_size(16)));
typedef unsigned char v8qi __attribute__((vector_size(8)));

NI double add_d(double a, double b)
{
    double r;
    __asm__("fadd %d0, %d1, %d2" : "=w"(r) : "w"(a), "w"(b));
    return r;
}
NI float mul_s(float a, float b)
{
    float r;
    __asm__("fmul %s0, %s1, %s2" : "=w"(r) : "w"(a), "w"(b));
    return r;
}
NI double inout_d(double a)
{
    __asm__("fadd %d0, %d0, %d0" : "+w"(a));
    return a;
}
NI double tied_d(double a)
{
    double r;
    __asm__("fneg %d0, %d0" : "=w"(r) : "0"(a));
    return r;
}
NI double load_d(const double *p)
{
    double r;
    __asm__("ldr %d0, [%1]" : "=w"(r) : "r"(p));
    return r;
}
NI float low_y(float a)
{
    float r;
    __asm__("fsqrt %s0, %s1" : "=w"(r) : "w"(a));
    return r;
}
NI void low_x(v4sf *p)
{
    v4sf a = *p, r;
    __asm__("fadd %0.4s, %1.4s, %1.4s" : "=x"(r) : "x"(a));
    *p = r;
}
/* (vectors through memory: VIR passes no vector arguments yet) */
NI void vadd(v4sf *out, const v4sf *x, const v4sf *y)
{
    v4sf r, a = *x, b = *y;
    __asm__("fadd %0.4s, %1.4s, %2.4s" : "=w"(r) : "w"(a), "w"(b));
    *out = r;
}
NI void vinout(v4si *p)
{
    v4si a = *p;
    __asm__("add %0.4s, %0.4s, %0.4s" : "+w"(a));
    *p = a;
}
NI void vq(v4si *out, const int *p)
{
    v4si r;
    __asm__("ldr %q0, [%1]" : "=w"(r) : "r"(p));
    *out = r;
}
NI void half(v8qi *p, const v8qi *q)
{
    v8qi a = *p, b = *q;
    __asm__("add %0.8b, %0.8b, %1.8b" : "+w"(a) : "w"(b));
    *p = a;
}
NI unsigned char half_min(const v8qi *q)
{
    v8qi r, b = *q;
    __asm__("uminv %b0, %1.8b" : "=w"(r) : "w"(b));
    return r[0];
}
NI double across(double a, double b)
{
    double r;
    __asm__("fmov d0, #1.0\n\tfmov d1, #2.0\n\tfmov d16, #3.0\n\tfadd %d0, d0, d16"
            : "=w"(r)
            :
            : "v0", "v1", "v16");
    return r + a * 10 + b * 100;
}
NI double two_out(double a, double *hi)
{
    double x, y;
    __asm__("fadd %d0, %d2, %d2\n\tfmul %d1, %d2, %d2" : "=&w"(x), "=w"(y) : "w"(a));
    *hi = y;
    return x;
}
NI long mixed(double a, long b)
{
    long r, t;
    __asm__("fcvtzs %1, %d2\n\tadd %0, %1, %3" : "=r"(r), "=&r"(t) : "w"(a), "r"(b));
    (void)t;
    return r;
}
#endif

int main(void)
{
#if defined(__aarch64__)
    double d[1] = {6.25}, hi = 0;
    int iv[4] = {1, 2, 3, 4};
    printf("%g %g %g %g %g %g\n", add_d(1.5, 2.25), mul_s(3, 4), inout_d(2.5),
           tied_d(7), load_d(d), low_y(16));
    v4sf a = {1, 2, 3, 4}, b = {10, 20, 30, 40};
    v4sf s;
    vadd(&s, &a, &b);
    v4si t = {5, 6, 7, 8}, q;
    vinout(&t);
    vq(&q, iv);
    low_x(&a);
    printf("%g %g %g %g %g\n", s[0], s[1], s[2], s[3], a[3]);
    printf("%d %d %d %d %d %d %d %d\n", t[0], t[1], t[2], t[3], q[0], q[1], q[2],
           q[3]);
    v8qi h = {1, 2, 3, 4, 5, 6, 7, 8}, g = {10, 20, 30, 40, 50, 60, 70, 9};
    half(&h, &g);
    printf("%d %d %d %d\n", h[0], h[7], half_min(&g), half_min(&h));
    printf("%g %g %g %ld\n", across(1, 2), two_out(3, &hi), hi, mixed(9.75, 5));
#endif
    return 0;
}
