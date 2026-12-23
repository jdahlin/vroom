/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]: a call, in a class template, of a constexpr member template
   of it names one that depends on the class's parameters: its body is not
   instantiated there */
template <typename F> struct Fp {
    F f{};
    template <typename Float> constexpr auto assign(Float n) -> bool
    {
        auto closer = f == 0 && n > 1;
        return closer;
    }
    template <typename Float> constexpr auto other(Float n) -> bool
    {
        return assign(static_cast<double>(n));
    }
    /* (but a constant expression of the template evaluates its own) */
    template <typename Float> static constexpr int twice(Float n)
    {
        auto doubled = n * 2;
        return int(doubled);
    }
    static constexpr int user(int k) { return twice(double(k)); }
};
static_assert(Fp<long>::user(4) == 8);
int main()
{
    Fp<unsigned long> x{};
    return x.other(2.0f) != 1;
}
