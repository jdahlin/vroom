/* diag-mode: -c */ /* diag-vxx-flags: -O2 -std=c++20 --target=x86_64-linux-gnu */
/* what a function asks about its parameters is answered where it is inlined: a call of a function declared with
   error that is left, and an operand of assembly that is no constant, are errors there, as for clang */
#define INLINE static inline __attribute__((always_inline))
#define LINKAGE extern "C"

LINKAGE void bad(void) __attribute__((error("too large")));
LINKAGE void old(void) __attribute__((warning("use another")));

INLINE void check(int x)
{
    if (!__builtin_constant_p(x) || x > 8)
        bad();
}
INLINE void immediate(int x)
{
    __asm__ volatile("# %0" ::"i"(x));
}
INLINE void small_immediate(int x)
{
    __asm__ volatile("# %0" ::"I"(x));
}

void is_small(void)
{
    check(3);
}
void is_large(void)
{
    check(9);
}
void is_unknown(int x)
{
    check(x);
}
void is_old(void)
{
    old();
}
void immediates(void)
{
    immediate(1000);
    small_immediate(31);
}
void no_immediate(int x)
{
    immediate(x);
}
void out_of_range(void)
{
    small_immediate(77);
}
void no_small_immediate(int x)
{
    small_immediate(x);
}
