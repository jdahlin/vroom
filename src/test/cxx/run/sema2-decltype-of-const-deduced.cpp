/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.type.decltype]/1: decltype of a constexpr variable whose type a template's instantiation deduces */
template <class T, T v> struct Constant {
    static constexpr T value = v;
};
template <class... T> struct Tuple {
};
template <int I, class T> struct Element;
template <int I, class F, class... T> struct Element<I, Tuple<F, T...>> : Element<I - 1, Tuple<T...>> {
};
template <class F, class... T> struct Element<0, Tuple<F, T...>> {
    using type = F;
};
template <int I, class T> struct Element<I, const T> : Element<I, T> {
};
template <int... I> struct Sequence {
};
template <int N> struct Operands {
    static consteval auto tuple() { return Tuple<Constant<int, N>, Constant<int, N + 1>>{}; }
    static constexpr int first()
    {
        constexpr auto all = tuple();
        return Element<0, decltype(all)>::type::value;
    }
    template <class F> static constexpr void each(F &&f)
    {
        constexpr auto all = tuple();
        [&]<int... I>(Sequence<I...>) {
            (..., f.template operator()<Element<I, decltype(all)>::type::value, I>());
        }(Sequence<0, 1>{});
    }
};
int main()
{
    int sum = 0;
    Operands<3>::each([&]<int op, int i>() { sum += op * 10 + i; });
    return !(sum == 71 && Operands<3>::first() == 3);
}
