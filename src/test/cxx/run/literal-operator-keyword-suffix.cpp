// [over.literal]/1, [lex.ext]: a literal-operator-id whose suffix is spelled
// like a keyword (<complex>'s operator""if and operator""il)
struct C {
    double re, im;
};
constexpr C operator""i(unsigned long long v) { return {0.0, double(v)}; }
constexpr C operator""if(long double v) { return {0.0, double(v)}; }
constexpr C operator""il(long double v) { return {0.0, double(v) * 2}; }
int main()
{
    C a = 3i;
    C b = 2.5if;
    C c = 1.0il;
    if (a.im != 3.0 || b.im != 2.5 || c.im != 2.0)
        return 1;
    C d = 1.5if;
    if (d.im != 1.5)
        return 2;
    return 0;
}
