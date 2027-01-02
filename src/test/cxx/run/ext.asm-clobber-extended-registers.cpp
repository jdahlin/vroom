// Registers that no value is ever in may be clobbered by name, without the extension that has them, as clang allows:
// APX's r16 to r31, AVX-512's k0 to k7, MMX's and the x87 stack.  Boost.Context names every one.
__attribute__((noinline)) int switched(int a, int b)
{
    int sum = a + b;
#ifdef __x86_64__
    __asm__ volatile("" : "+r"(a) : : "r16", "r17", "r18", "r19", "r20", "r21",
                     "r22", "r23", "r24", "r25", "r26", "r27", "r28", "r29",
                     "r30", "r31", "r16d", "r31b", "xmm16", "xmm31", "k0", "k7",
                     "mm0", "mm7", "st", "st(7)", "memory", "cc");
#endif
    return sum * a;
}

int main()
{
    return switched(3, 4) != 21;
}
