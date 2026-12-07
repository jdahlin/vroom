/* vcc-flags: -fstrict-aliasing */
/* -fstrict-aliasing with may_alias: the type does not keep the attribute, so a TU with
   one has no type-based aliasing (walk_alias_class); the store through the may_alias
   type is seen by the second load. */
#include <stdio.h>

typedef unsigned short __attribute__((may_alias)) alias_u16;

__attribute__((noinline)) unsigned through_may_alias(unsigned *p, alias_u16 *h)
{
    unsigned a = *p;
    *h = 0xbeef;
    return a + *p;
}

int main(void)
{
    unsigned x = 1;

    printf("%x\n", through_may_alias(&x, (alias_u16 *)&x));
    return 0;
}
