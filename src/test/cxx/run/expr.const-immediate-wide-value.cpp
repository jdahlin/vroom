/* [expr.const]/13: the value of an immediate invocation whose type no
   register holds is stored as such, in every place it can be (it was read
   as an address: an internal error, or another constant's value) */
consteval long double third(long double x)
{
    return x / 3;
}
#ifdef __SIZEOF_FLOAT128__
consteval __float128 quad()
{
    return 1.5;
}
#endif
#ifdef __FLT16_MANT_DIG__
consteval _Float16 half()
{
    return 2.5;
}
#endif
struct Members {
    long double a = third(0.75L);
    long double b[2] = {third(3), third(6) * 2};
};
static long double pass(long double x, volatile long double y)
{
    return x + y;
}

int main()
{
    volatile long double tenth = 0.1L, three = 3;
    if (third(0.1L) != tenth / three)
        return 1;
    if (pass(third(3), third(6)) != 3 || !third(3))
        return 2;
    Members m;
    if (m.a != 0.25L || m.b[0] != 1 || m.b[1] != 4)
        return 3;
    const long double &bound = third(9);
    static long double kept = third(12);
    auto closure = [] { return third(15); };
    if (bound != 3 || kept != 4 || closure() != 5)
        return 4;
#ifdef __SIZEOF_FLOAT128__
    __float128 q = quad();
    if (q != 1.5 || -quad() != -1.5)
        return 5;
#endif
#ifdef __FLT16_MANT_DIG__
    _Float16 h = half();
    if (h != 2.5 || h * half() != 6.25)
        return 6;
#endif
    return int(third(21)) == 7 ? 0 : 7;
}
