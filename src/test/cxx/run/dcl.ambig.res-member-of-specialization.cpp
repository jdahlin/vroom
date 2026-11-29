/* [dcl.ambig.res]/2, [temp.dep.type]/6: a parenthesized qualified-id whose
   nested-name-specifier goes through a member the parser cannot look into
   is an expression, not a cast (V8's OperandScaler). */
enum class operand { a };
enum class scale { one = 1 };
template <bool> struct info;
template <> struct info<true> {
    static constexpr int size = 3;
    static constexpr bool scalable = true;
};
template <operand> struct traits;
template <> struct traits<operand::a> {
    using type_info = info<true>;
};
template <operand o, scale s> struct scaler {
    static constexpr int size =
        static_cast<int>(traits<o>::type_info::size) *
        (traits<o>::type_info::scalable ? static_cast<int>(s) : 1);
};
template <int N> struct holder {
    struct inner {
        static constexpr int value = N;
    };
};
template <int N> int parenthesized()
{
    return (holder<N>::inner::value);
}
int plain()
{
    return (holder<4>::inner::value);
}
int main()
{
    return scaler<operand::a, scale::one>::size + parenthesized<5>() +
           plain() - 12;
}
