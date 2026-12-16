/* cxx-run-flags: -std=c++20 */
/* [expr.const], [lex.fcon]: a constexpr long double initialized by a literal
   that a double does not hold (std::numbers::pi_v<long double>) is a constant
   initialization; its value is not modelled, so nothing computes with it at
   compile time, and it is read at run time as the literal. */
template <class T> inline constexpr T pi_v = static_cast<T>(3.14159265358979323846);
template <> inline constexpr long double pi_v<long double> = 3.141592653589793238462643383279502884L;
constexpr long double e = 2.718281828459045235360287471352662498L;
int main()
{
    long double p = pi_v<long double>;
    if (p < 3.14L || p > 3.15L)
        return 1;
    if (e < 2.71L || e > 2.72L)
        return 2;
    /* the bits past a double's 53 are kept, where long double has them */
    if (sizeof(long double) > sizeof(double) && p == static_cast<double>(p))
        return 3;
    return 0;
}
