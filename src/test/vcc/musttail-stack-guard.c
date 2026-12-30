/*% skip when=os:emscripten why=no tail calls without the tail-call feature, which is not in the default set: the chains overflow the stack (clang 23 too) */
/* musttail in functions with a stack guard: it is checked before the jump, which leaves the callee's address
   and the arguments as they are.  The chains overflow the stack if a link is an ordinary call. */
/* vcc-flags: -fstack-protector-all */
#include <stdio.h>
#include <stdlib.h>

#define TAIL __attribute__((musttail))
#define DEPTH 1000000L

/* the bare test runtime has no guard: one here, weak, as a libc's */
__attribute__((weak)) unsigned long __stack_chk_guard = 0x5a17c0dedeadbeefUL;

__attribute__((weak)) void __stack_chk_fail(void)
{
    printf("stack smashing caught\n");
    exit(1);
}

typedef struct op op;
typedef long (*step_fn)(const op *program, long n, long a, long b, long c,
                        long d, double x);
struct op {
    step_fn fn;
};

static long finish(const op *program, long n, long a, long b, long c, long d,
                   double x)
{
    (void)program;
    return n + a * 3 + b * 5 + c * 7 + d * 11 + (long)x;
}

/* through a pointer */
static long turn(const op *program, long n, long a, long b, long c, long d,
                 double x)
{
    volatile char pad[200];

    pad[n & 127] = 1;
    if (!n)
        TAIL return program[1].fn(program, n, a, b, c, d, x);
    TAIL return program->fn(program, n - pad[n & 127], b, c, d, a, x + 1.0);
}

static __attribute__((noinline)) long last(long n)
{
    return n + 41;
}

/* a direct call, the statement of an if and of an else */
static __attribute__((noinline)) long down(long n)
{
    volatile char pad[16];

    pad[n & 15] = 1;
    if (n > 1)
        TAIL return down(n - pad[n & 15]);
    else
        TAIL return last(n);
}

int main(void)
{
    static const op program[] = {{turn}, {finish}};

    printf("%ld\n", down(DEPTH));
    printf("%ld\n", program->fn(program, DEPTH, 1, 2, 3, 4, 0.5));
    return 0;
}
