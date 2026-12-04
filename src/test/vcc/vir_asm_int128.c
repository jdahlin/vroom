/* vcc-noref: clang rejects %H of an __int128 "r" operand and gives the
   operand one register; GCC's two-register meaning, as vcc's direct emitter */
/* __int128 "r" operands on arm64 through VIR: two consecutive registers,
   %H the second, loaded from and stored to the operand's address
   (an arm64 test: other targets exit 0 at once) */

#if defined(__aarch64__)
__attribute__((noinline)) unsigned __int128 add_one(unsigned __int128 x)
{
    __asm__("adds %0, %0, #1\n\tadc %H0, %H0, xzr" : "+r"(x));
    return x;
}

__attribute__((noinline)) unsigned long high(unsigned __int128 x)
{
    unsigned long r;
    __asm__("mov %0, %H1" : "=r"(r) : "r"(x));
    return r;
}

__attribute__((noinline)) unsigned __int128 make(unsigned long h,
                                                 unsigned long l)
{
    unsigned __int128 r;
    __asm__("mov %0, %2\n\tmov %H0, %1" : "=r"(r) : "r"(h), "r"(l));
    return r;
}

int main(void)
{
    unsigned __int128 one = (unsigned __int128)1 << 64;

    if (add_one(~0ull) != one || add_one(5) != 6)
        return 1;
    if (high((unsigned __int128)9 << 64 | 3) != 9)
        return 2;
    if (make(4, 7) != ((unsigned __int128)4 << 64 | 7))
        return 3;
    return 0;
}
#else
int main(void)
{
    return 0;
}
#endif
