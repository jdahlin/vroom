// [expr.cond]/4: `x ? p->a : p->b` of two bit-fields is an lvalue of the
// field's type; reading it reads the field the condition chooses (gcc's
// pr126501; nested, and with a plain member on one side).
#include <stdio.h>

struct F {
    unsigned int f0 : 2, f1 : 2, f2 : 2;
    unsigned int whole;
};

__attribute__((noinline)) int pick(F *p, int x)
{
    return x ? p->f0 : p->f2;
}

__attribute__((noinline)) int nested(F *p, int x, int y)
{
    return x ? (y ? p->f0 : p->f1) : p->f2;
}

__attribute__((noinline)) unsigned mixed(F *p, int x)
{
    unsigned v = x ? p->f1 : p->whole;
    return v;
}

int main()
{
    F s = {1, 2, 3, 9};
    printf("%d %d %d %d %d %u %u\n", pick(&s, 1), pick(&s, 0), nested(&s, 1, 1),
           nested(&s, 1, 0), nested(&s, 0, 1), mixed(&s, 1), mixed(&s, 0));
    return 0;
}
