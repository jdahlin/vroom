//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
//% flags -std=c++14
/* An input of asm goto in the register of an output (the C test's functions), and an asm goto
   with more register outputs than 16 inputs' worth: each is an input and its slot's address. */
#define main c_main
#include "../../vcc/asm-goto-input-in-output.c"
#undef main

#ifdef __aarch64__
__attribute__((noinline)) static unsigned long many(unsigned long v)
{
    unsigned long a, b, c, d, e, f, g, h, i;

    asm goto("add %0, %9, #1\n\tadd %1, %0, #1\n\tadd %2, %1, #1\n\t"
             "add %3, %2, #1\n\tadd %4, %3, #1\n\tadd %5, %4, #1\n\t"
             "add %6, %5, #1\n\tadd %7, %6, #1\n\tadd %8, %7, %9\n\ttbnz %8, #0, %l10"
             : "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(d), "=&r"(e), "=&r"(f), "=&r"(g),
               "=&r"(h), "=&r"(i)
             : "r"(v)
             :
             : odd);
    return a + b + c + d + e + f + g + h + i;
odd:
    return 0;
}
#else
static unsigned long many(unsigned long v)
{
    return 9 * v + 44 + v;
}
#endif

int main()
{
    if (many(10) != 144) /* 11 + ... + 18, then 28 */
        return 10;
    return c_main();
}
