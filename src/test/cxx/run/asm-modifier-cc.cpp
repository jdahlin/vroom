/* [ext:gnu_asm_statements], [impl.clang]: %cc prints an operand as %c does, and
   "X" of a constant pointer to a function is its symbol: libc++ defines one
   symbol as another so (overridable_function.h) */
extern "C" int printf(const char *, ...);

extern "C" int forty_two()
{
    return 42;
}

#ifdef __x86_64__
template <int (*F)()> struct Again {
    [[gnu::visibility("hidden")]] static int made();
};

template <int (*F)()> int through()
{
    __asm__("%cc0 = %cc1" : : "X"(Again<F>::made), "X"(F));
    return Again<F>::made();
}

constexpr auto held = &forty_two;
[[gnu::visibility("hidden")]] int from_variable();
int both()
{
    __asm__("%cc[to] = %c[from]"
            :
            : [to] "X"(from_variable), [from] "X"((void *)held));
    __asm__(".if %cc0 != 5 || %cc[named] != -7\n.error \"value\"\n.endif"
            :
            : "i"(5), [named] "i"(-7));
    return from_variable();
}
#else
template <int (*F)()> int through()
{
    return F();
}
int both()
{
    return forty_two();
}
#endif

int main()
{
    printf("%d %d\n", through<forty_two>(), both());
}
