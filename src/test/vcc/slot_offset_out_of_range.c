/* An index out of any object's range on a path never taken: the simplifier
   folded it into the slot address ($s+0x7bbfbbfbbeefdead*4), which the
   x86-64 lowering cannot place, and -O2 refused the function ("a symbol or
   slot address beyond the 32-bit range"; gcc-torture pr94734 with
   promote-again left out, doc/PLAN-vir-passes.md V0).  Clang compiles it. */
#include <stdio.h>

__attribute__((noinline)) static void use(int *p)
{
    p[3] = 7;
}

__attribute__((noinline)) static int f(int c)
{
    int arr[16];

    use(arr);
    if (c)
        arr[0xdeadbeefbeefdeadUL] = 1;
    return arr[3];
}

int main(void)
{
    printf("%d\n", f(0));
    return 0;
}
