/* The x87 and SSE control state a program starts with, and after a long double round trip: control word 0x37f
   (extended precision, round to nearest, all exceptions masked), status word 0 (stack top 0, no exception flag),
   every register tagged empty (tag word 0xffff), MXCSR 0x1f80 (no sticky exception flag).  A loader that runs the
   programs of a shard in one process must reset the state between them.  A run that only fails in CI (an emulator, a loader
   that left state behind, a neighbouring test that leaked a register) prints the words it found.  x86-64 only. */
#include <stdint.h>
#include <stdio.h>

#if defined(__x86_64__)

typedef struct {
    uint32_t control, status, tag, instruction, selector, operand, operand_selector;
} X87Env;

static void state_read(X87Env *env, uint32_t *mxcsr)
{
    __asm__ volatile("fnstenv %0" : "=m"(*env));
    __asm__ volatile("fldenv %0" : : "m"(*env));
    __asm__ volatile("stmxcsr %0" : "=m"(*mxcsr));
}

static int state_check(const char *when)
{
    X87Env env;
    uint32_t mxcsr;
    state_read(&env, &mxcsr);
    uint32_t control = env.control & 0xffff, status = env.status & 0xffff, tag = env.tag & 0xffff;
    if (control == 0x37f && status == 0 && tag == 0xffff && mxcsr == 0x1f80)
        return 0;
    printf("%s: control 0x%x status 0x%x tag 0x%x mxcsr 0x%x (expected 0x37f 0x0 0xffff 0x1f80)\n", when, control,
           status, tag, mxcsr);
    return 1;
}

static long double raise_to(long double base, int n)
{
    long double result = 1.0L;
    while (n-- > 0)
        result *= base;
    return result;
}

int main(void)
{
    int bad = state_check("at start");
    volatile long double x = 1.5L;
    long double y = raise_to(x, 3);
    if (y != 3.375L) {
        printf("1.5^3 = %Lg\n", y);
        bad = 1;
    }
    bad |= state_check("after a long double loop");
    volatile long double zero = 0.0L;
    long double nan = zero / zero; /* the invalid-operation flag is set now: the status word keeps it, masked */
    (void)nan;
    __asm__ volatile("fnclex");
    bad |= state_check("after fnclex");
    if (!bad)
        printf("x87 start state ok\n");
    return bad;
}

#else

int main(void)
{
    printf("x87 start state ok\n");
    return 0;
}

#endif
