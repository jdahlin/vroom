/* [expr.context]/2: which discarded-value expressions of a volatile type are read: an id-expression,
   subscripting, member access, indirection, a pointer-to-member operation, a comma whose right
   operand is one, in a statement, a comma's left operand, a cast to void and a for's increment.
   An assignment, a cast and a call's result are not, nor ([impl.clang]) a class.
   (clang reads nothing in s->*m, whose type it takes without the object's volatile; GCC does) */
struct S { int n; int bits : 5; int a[3]; };
struct T { volatile int n; static volatile int shared; volatile int &of_reference; };
extern volatile int v, w, arr[4];
extern volatile S vs;
volatile int &function();
extern "C" {
/* ld 1 st 0 */ void f1(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { s->n; }
/* ld 1 st 0 */ void f2(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { (s->n); }
/* ld 1 st 0 */ void f3(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { (*s).n; }
/* ld 1 st 0 */ void f4(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { s->bits; }
/* ld 1 st 0 */ void f5(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { s->a[1]; }
/* ld 0 st 0 */ void f6(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { s->a; }
/* ld 1 st 0 */ void f7(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { t->n; }
/* ld 1 st 0 */ void f8(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { vs.n; }
/* ld 0 st 0 */ void f9(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { vs; }
/* ld 0 st 0 */ void f10(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { *s; }
/* ld 1 st 0 */ void f11(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { v; }
/* ld 1 st 0 */ void f12(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { *p; }
/* ld 1 st 0 */ void f13(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { p[1]; }
/* ld 1 st 0 */ void f14(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { arr[1]; }
/* ld 1 st 0 */ void f15(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { s->*m; }
/* ld 1 st 0 */ void f16(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { t->*mv; }
/* ld 1 st 0 */ void f17(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { t->shared; }
/* ld 2 st 0 */ void f18(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { t->of_reference; }
/* ld 1 st 0 */ void f19(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { i, v; }
/* ld 1 st 0 */ void f20(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { v, i; }
/* ld 2 st 0 */ void f21(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { v, w; }
/* ld 2 st 0 */ void f22(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { s->n, t->n; }
/* ld 1 st 0 */ void f23(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { (void)v; }
/* ld 1 st 0 */ void f24(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { (void)s->n; }
/* ld 1 st 0 */ void f25(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { static_cast<void>(s->n); }
/* ld 1 st 0 */ void f26(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { void(t->n); }
/* ld 1 st 0 */ void f27(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { (void)(i, v); }
/* ld 0 st 1 */ void f28(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { v = i; }
/* ld 0 st 1 */ void f29(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { (v = i), i; }
/* ld 1 st 1 */ void f30(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { ++v, i; }
/* ld 0 st 0 */ void f31(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { static_cast<volatile int &>(*q); }
/* ld 0 st 0 */ void f32(volatile S *s, T *t, volatile int *p, int *q, int S::*m, volatile int T::*mv, int i) { vs, i; }
/* ld 1 st 0 */ void increment(volatile S *s) { for (bool more = true; more; s->n) more = false; }
/* ld 1 st 0 */ void chosen(volatile S *s) { true ? s->n : v; }
/* ld 0 st 0 */ void assigned_or(volatile S *s) { true ? s->n : throw 1; }
}
template <class T, class M> void of_template(T *s, M &r)
{
    s->n;
    (void)s->n;
    s->n, r;
    for (bool more = true; more; r)
        more = false;
}
template <class... T> void folded(T &...r) { (r, ...); }
extern "C" {
/* ld 5 st 0 */ void instantiated(volatile S *s) { of_template(s, v); }
/* ld 2 st 0 */ void fold(void) { folded(v, w); }
}
