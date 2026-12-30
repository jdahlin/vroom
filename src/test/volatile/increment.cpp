/* [expr.pre.incr]: ++E's value is what was stored, and a volatile E is not read again for it; E1 op= E2 and
   E1 = E2 used as values are.  Counts are clang's at -O2. */
struct S {
    bool f : 1;
    int g : 5;
    int n;
};
extern "C" {
/* ld 1 st 1 */ int step(volatile int *p) { return ++*p; }
/* ld 1 st 1 */ int step_down(volatile int *p) { return --*p; }
/* ld 1 st 1 */ int step_member(volatile S *s) { return ++s->n; }
/* ld 2 st 1 */ int step_bit_field(volatile S *s) { return ++s->g; }
/* ld 2 st 1 */ int step_bit_field_down(volatile S *s) { return --s->g; }
/* ld 2 st 1 */ int step_after(volatile S *s) { return s->g++; }
/* ld 2 st 1 */ int compound(volatile int *p) { return *p += 3; }
/* ld 1 st 1 */ int assign(volatile int *p) { return *p = 3; }
/* ld 3 st 1 */ int compound_bit_field(volatile S *s) { return s->g += 3; }
/* ld 2 st 1 */ int assign_bit_field(volatile S *s) { return s->g = 3; }
}
