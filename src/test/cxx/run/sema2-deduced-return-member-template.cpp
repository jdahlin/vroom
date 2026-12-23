/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.spec.auto]/12: the return type of a member template of the current
   instantiation is deduced once it is instantiated */
template <int... N> struct Sums {
    template <int Scale> static constexpr auto sum()
    {
        int r = 0;
        ((r += N * Scale), ...);
        return r;
    }
    template <class T> static constexpr auto of(T) { return sizeof...(N); }
    static constexpr auto twice = sum<2>();
    static constexpr auto thrice = Sums::template sum<3>();
    static constexpr unsigned long count = of(1);
};

int main()
{
    return Sums<1, 2>::twice - 6 + Sums<1, 2, 3>::thrice - 18 +
           static_cast<int>(Sums<4, 5>::count) - 2;
}
