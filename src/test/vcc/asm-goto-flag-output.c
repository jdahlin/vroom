/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/* A flag output of asm goto is set on the label's way too, not only on the one that falls through:
 * its slot had the bits the register held before. */
__attribute__((noinline)) static int compare(unsigned a, unsigned b)
{
    int less = 7;

#if defined(__aarch64__)
    __asm__ goto("cmp %w1, %w2\n\tb.ne %l3" : "=@cclo"(less) : "r"(a), "r"(b) : : differ);
#else
    __asm__ goto("cmpl %2, %1\n\tjne %l3" : "=@ccb"(less) : "r"(a), "r"(b) : : differ);
#endif
    return less;
differ:
    return less + 10;
}

int main(void)
{
    if (compare(3, 3) != 0)
        return 1;
    if (compare(1, 2) != 11)
        return 2;
    if (compare(2, 1) != 10)
        return 3;
    return 0;
}
