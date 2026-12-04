/* __builtin_stack_address: the stack pointer, near the function's locals (clang
   may read it before the frame is allocated, so no order against them), never
   below a callee's. */
#include <stdio.h>

__attribute__((noinline)) static void *callee_sp(void)
{
    return __builtin_stack_address();
}

__attribute__((noinline)) static int check(void)
{
    volatile char buf[64];
    char *sp = (char *)__builtin_stack_address();
    char *inner = (char *)callee_sp();

    buf[0] = 1;
    if (sp - (char *)&buf[0] > 4096 || (char *)&buf[0] - sp > 4096)
        return 1;
    if (inner > sp)
        return 2;
    return 0;
}

int main(void)
{
    int r = check();

    printf("%d\n", r);
    return r;
}
