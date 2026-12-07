/* vcc-flags: -fstrict-aliasing */
/* -fstrict-aliasing: an access through a union member array is one through the union, whether it
   is written u.i[0] or *u.i: `*u.i = 0; *u.f = 1.0f; return *u.i;` reads what the float store
   wrote (GCC documents type punning through a union member). */
#include <stdio.h>

union u {
    int i[1];
    float f[1];
};

__attribute__((noinline)) int by_deref(union u *u)
{
    *u->i = 0;
    *u->f = 1.0f;
    return *u->i;
}

__attribute__((noinline)) int by_index(union u *u)
{
    u->i[0] = 0;
    u->f[0] = 1.0f;
    return u->i[0];
}

__attribute__((noinline)) int by_object(void)
{
    union u v;

    *v.i = 0;
    *v.f = 1.0f;
    return *v.i;
}

int main(void)
{
    union u v;

    printf("%x %x %x\n", by_deref(&v), by_index(&v), by_object());
    return 0;
}
