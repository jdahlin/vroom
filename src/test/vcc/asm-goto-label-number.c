/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/* The labels of an asm goto are numbered after the operands, and a "+" output is two: itself and,
 * behind the inputs, the input tied to it.  arm64 counted it once and went to the next label. */
__attribute__((noinline)) static int numbered(int a, int b)
{
#if defined(__aarch64__)
    __asm__ goto("add %w0, %w0, %w1\n\tcmp %w2, #10\n\tb.eq %l3\n\tb.gt %l4" : "+r"(a) : "r"(b) : "cc" : ten, more);
#else
    __asm__ goto("addl %1, %0\n\tcmpl $10, %2\n\tje %l3\n\tjg %l4" : "+r"(a) : "r"(b) : "cc" : ten, more);
#endif
    return a;
ten:
    return 100 + a;
more:
    return 200 + a;
}

int main(void)
{
    if (numbered(1, 2) != 3)
        return 1;
    if (numbered(4, 6) != 110)
        return 2;
    if (numbered(9, 6) != 215)
        return 3;
    return 0;
}
