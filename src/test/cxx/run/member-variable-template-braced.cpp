/* [temp.pre]/3, [dcl.init.general]: a static data member template with a braced initializer, no = (libstdc++'s
   std::span: template<size_t N> static inline constexpr integral_constant<size_t, N> __v{}) */
template <class T, T V> struct Constant {
    static constexpr T value = V;
};
template <class T> struct Holder {
    template <unsigned N>
    static inline constexpr Constant<unsigned, N> tag{};
    template <unsigned N>
    static constexpr int number{};
    static constexpr unsigned f() { return tag<7>.value + number<2>; }
};
int main()
{
    if (Holder<int>::f() != 7)
        return 1;
    return 0;
}
