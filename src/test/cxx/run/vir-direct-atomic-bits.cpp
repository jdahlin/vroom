// [ext:clang_atomic] fetch_and, or, xor and nand of every width
/* cxx-run-vflags: -fvir-cxx=only */
template <class T> __attribute__((noinline)) bool check(T start, T operand)
{
    volatile T x = start;
    if (__atomic_fetch_and(&x, operand, 5) != start ||
        x != T(start & operand))
        return false;
    x = start;
    if (__atomic_fetch_or(&x, operand, 5) != start || x != T(start | operand))
        return false;
    x = start;
    if (__atomic_xor_fetch(&x, operand, 5) != T(start ^ operand) ||
        x != T(start ^ operand))
        return false;
    x = start;
    if (__atomic_fetch_nand(&x, operand, 5) != start ||
        x != T(~(start & operand)))
        return false;
    x = start;
    return __atomic_or_fetch(&x, operand, 5) == T(start | operand);
}

int main()
{
    if (!check<signed char>(-100, 0x35) || !check<unsigned short>(0xf0f0, 0x0ff0))
        return 1;
    if (!check<int>(-7, 0x1234) || !check<unsigned long>(~0UL - 5, 1UL << 40))
        return 2;
    return 0;
}
