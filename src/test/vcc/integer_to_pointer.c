/* An integer cast to a pointer is cut to the pointer's width: on wasm32 a pointer is held in
   64 bits by the code generator, whose upper half a comparison sees. */
#include <stdio.h>
#include <string.h>

typedef void *pointer;

static __attribute__((noinline)) int same_int(pointer *p, int i)
{
    return *p == (pointer)(long)i;
}

static __attribute__((noinline)) int same_wide(pointer *p, long long i)
{
    return *p == (pointer)i;
}

static __attribute__((noinline)) int is_failed(pointer *p)
{
    return *p == (pointer)-1;
}

static __attribute__((noinline)) unsigned long long widened(long long i)
{
    return (unsigned long long)(pointer)i;
}

int main(void)
{
    pointer p;

    memset(&p, 0xff, sizeof p);
    printf("%d %d %d\n", same_int(&p, -1), same_wide(&p, -1), is_failed(&p));
    printf("%d\n", widened(-2) == (unsigned long)-2);
    p = (pointer)16;
    printf("%d %d %d\n", same_int(&p, 16), same_wide(&p, 16), is_failed(&p));
    return 0;
}
