/* vcc-flags: -fstrict-aliasing */
/* -fstrict-aliasing (on from -O1, as clang): the accesses that must still see each
   other's stores.  Each function loads, stores through another lvalue, loads again;
   the second load must not be the first one's value
   (codegen/walk alias classes, vir/pass/simplify/load-forwarding.cpp).  may_alias is
   strict_aliasing_may_alias.c: it turns the TU's type-based aliasing off. */
#include <stdio.h>
#include <string.h>

union pun {
    float f;
    unsigned u;
    unsigned short h[2];
};

__attribute__((noinline)) unsigned through_union(union pun *p)
{
    unsigned a = p->u;
    p->f = 2.0f; /* a union member: may alias anything */
    return a + p->u;
}

__attribute__((noinline)) unsigned through_union_array(union pun *p, int i)
{
    unsigned a = p->u;
    p->h[i] = 0x1234; /* an element of a member array */
    return a + p->u;
}

__attribute__((noinline)) unsigned through_char(unsigned *p, unsigned char *c)
{
    unsigned a = *p;
    *c = 0x55;
    return a + *p;
}

__attribute__((noinline)) unsigned through_memcpy(unsigned *p, const float *f)
{
    unsigned a = *p;
    memcpy(p, f, sizeof *f);
    return a + *p;
}

__attribute__((noinline)) unsigned signed_and_unsigned(unsigned *p, int *q)
{
    unsigned a = *p;
    *q = -1; /* the signed variant of the type */
    return a + *p;
}

enum color { red, green, blue = 1u << 20 };

__attribute__((noinline)) unsigned enum_and_int(unsigned *p, enum color *e)
{
    unsigned a = *p;
    *e = blue; /* an enum is its underlying type */
    return a + *p;
}

struct pair {
    int a, b;
};

__attribute__((noinline)) int struct_copy(struct pair *p, struct pair *q)
{
    int a = p->a;
    *q = (struct pair){7, 8}; /* a record copy writes everything */
    return a + p->a;
}

int main(void)
{
    union pun u = {.u = 1};
    unsigned x = 1;
    float two = 2.0f;
    enum color e = red;
    struct pair s = {1, 2};

    printf("%x\n", through_union(&u));
    u.u = 1;
    printf("%x\n", through_union_array(&u, 0));
    printf("%x\n", through_char(&x, (unsigned char *)&x));
    x = 1;
    printf("%x\n", through_memcpy(&x, &two));
    x = 1;
    printf("%x\n", signed_and_unsigned(&x, (int *)&x));
    printf("%x\n", enum_and_int((unsigned *)&e, &e));
    printf("%d\n", struct_copy(&s, &s));
    return 0;
}
