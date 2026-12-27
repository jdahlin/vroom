/* [except.spec]/13: a member of a class template defaulted with a
   noexcept-specifier, whose copy an unevaluated operand asks for before the
   specification is instantiated */
//% flags -std=c++17
template <class T> T &&make() noexcept;
template <class T> struct Holder {
    T value;
    Holder &operator=(const Holder &) noexcept(sizeof(T) > 1) = default;
    Holder(const Holder &) noexcept(sizeof(T) > 1) = default;
};
template <class T> struct Copies {
    static constexpr bool constructs = noexcept(T(make<const T &>()));
    static constexpr bool assigns = noexcept(make<T &>() = make<const T &>());
};
template <class T> decltype(make<T &>() = make<const T &>()) named(int);
int main()
{
    if (!Copies<Holder<int>>::constructs || !Copies<Holder<int>>::assigns)
        return 1;
    if (Copies<Holder<char>>::constructs || Copies<Holder<char>>::assigns)
        return 2;
    return sizeof(named<Holder<long>>(0)) != sizeof(long);
}
