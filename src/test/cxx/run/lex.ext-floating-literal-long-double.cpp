/* [lex.ext]/4: a user-defined-floating-point-literal is a call of
   operator "" X(fL) when the set has an operator taking long double;
   one taking unsigned long long beside it serves the integer literals
   (/3); quotes are ignored. */
constexpr long double operator""_w(long double x) { return x * 2; }
constexpr int operator""_w(unsigned long long x) { return static_cast<int>(x); }
int main()
{
    long double a = 12.5_w;
    long double b = 1'000.25_w;
    long double c = 0x1p3_w;
    long double d = 2e1_w;
    if (a != 25.0L || b != 2000.5L || c != 16.0L || d != 40.0L)
        return 1;
    if (7_w != 7)
        return 2;
    return 0;
}
