/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/* An input of asm goto in the register of an output, tied ("0") or by the same register
 * variable or letter: the register held 0 on entry (found by vtest suite asm-random). */

__attribute__((noinline)) static unsigned tied(unsigned v)
{
    unsigned t;

#ifdef __x86_64__
    __asm__ goto("addl $1, %0\n\ttestl $1, %0\n\tjnz %l2" : "=&r"(t) : "0"(v) : "cc" : odd);
#else
    __asm__ goto("add %w0, %w0, #1\n\ttbnz %w0, #0, %l2" : "=&r"(t) : "0"(v) : "cc" : odd);
#endif
    return t;
odd:
    return t + 100;
}

__attribute__((noinline)) static unsigned long shared(unsigned long v)
{
    unsigned long t;

#ifdef __x86_64__
    __asm__ goto("addq $1, %q1\n\ttestl $1, %k0\n\tjnz %l2" : "=a"(t) : "a"(v) : "cc" : odd);
#else
    register unsigned long in __asm__("x3") = v;
    register unsigned long out __asm__("x3");
    __asm__ goto("add %0, %1, #1\n\ttbnz %0, #0, %l2" : "=r"(out) : "r"(in) : "cc" : odd);
    t = out;
    return t;
odd:
    t = out;
    return t + 100;
#endif
#ifdef __x86_64__
    return t;
odd:
    return t + 100;
#endif
}

/* the input stays alive, in a loop */
__attribute__((noinline)) static unsigned loop(unsigned v, unsigned long n)
{
    unsigned sum = 0;

    for (unsigned long i = 0; i < n; i++) {
        unsigned t;

#ifdef __x86_64__
        __asm__ goto("addl $1, %0\n\ttestl $1, %0\n\tjnz %l2" : "=&r"(t) : "0"(v) : "cc" : odd);
#else
        __asm__ goto("add %w0, %w0, #1\n\ttbnz %w0, #0, %l2" : "=&r"(t) : "0"(v) : "cc" : odd);
#endif
        sum += 1000;
odd:
        v += t;
        sum += t;
    }
    return sum;
}

int main(void)
{
    if (tied(5) != 6 || tied(6) != 107)
        return 1;
    if (shared(5) != 6 || shared(6) != 107)
        return 2;
    if (loop(4, 2) != 1015) /* t: 5 (odd), then 10 */
        return 3;
    return 0;
}
