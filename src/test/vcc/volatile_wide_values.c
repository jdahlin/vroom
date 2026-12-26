/* The value of an assignment to a volatile object is the one stored, and x++ gives the one it read (that the
   object is not read again: src/test/volatile/wide-values.c). */
extern void abort(void);
typedef __int128 I;
typedef _BitInt(100) B;
typedef _Complex double C;
struct F { unsigned a : 3; I w : 70; int i : 5; };
#define NOINLINE __attribute__((noinline))
NOINLINE I assign(volatile I *s, I v) { return *s = v; }
NOINLINE I pre(volatile I *s) { return ++*s; }
NOINLINE I post(volatile I *s) { return (*s)++; }
NOINLINE I minus(volatile I *s, int v) { return *s -= v; }
NOINLINE B bit_post(volatile B *s) { return (*s)--; }
NOINLINE B bit_times(volatile B *s) { return *s *= 3; }
NOINLINE long double wide_add(volatile long double *s) { return *s += 1; }
NOINLINE long double wide_post(volatile long double *s) { return (*s)++; }
NOINLINE double real(volatile C *s, C v) { return __real__(*s = v); }
NOINLINE C chain(volatile C *s, volatile C *t) { C x; x = *s = *t; return x; }
NOINLINE C complex_add(volatile C *s) { return *s += 2; }
NOINLINE I field(volatile struct F *s, I v) { return s->w = v; }
NOINLINE I field_add(volatile struct F *s) { return s->w += 1; }

int main(void)
{
    volatile I i = 7;
    volatile B b = 9;
    volatile long double l = 1.5L;
    volatile C c = 0, d = 3 + 4i;
    volatile struct F f = {5, 0, -3};
    I big = ((I)1 << 90) + 3, cut = ((I)1 << 69) + 11;

    if (assign(&i, big) != big || i != big || pre(&i) != big + 1 || post(&i) != big + 1 || i != big + 2)
        abort();
    if (minus(&i, 5) != big - 3 || i != big - 3)
        abort();
    if (bit_post(&b) != 9 || b != 8 || bit_times(&b) != 24 || b != 24)
        abort();
    if (wide_add(&l) != 2.5L || wide_post(&l) != 2.5L || l != 3.5L)
        abort();
    if (real(&c, 6 + 1i) != 6 || __imag__ c != 1 || chain(&c, &d) != 3 + 4i || c != 3 + 4i)
        abort();
    if (complex_add(&c) != 5 + 4i || c != 5 + 4i)
        abort();
    /* the value is the field's: cut to 70 bits, sign-extended */
    if (field(&f, cut) != cut - ((I)1 << 70) || f.w != cut - ((I)1 << 70) || f.a != 5 || f.i != -3)
        abort();
    if (field_add(&f) != cut + 1 - ((I)1 << 70) || f.a != 5 || f.i != -3)
        abort();
    return 0;
}
