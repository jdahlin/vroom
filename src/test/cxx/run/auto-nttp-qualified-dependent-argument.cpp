// [temp.dep.constexpr]/2, [temp.arg.nontype]/1: T::value as the argument of a
// template <auto X> parameter in a function template's trailing return type
// (libc++'s constant_wrapper): value-dependent, the placeholder deduced at the
// instantiation.
template <auto X> struct cw {
    static constexpr auto value = X;
};
struct I {
    static constexpr int value = 3;
};
template <class T> constexpr auto neg(T) noexcept -> cw<(-T::value)> {
    return {};
}
template <class T> constexpr auto same(T) noexcept -> cw<T::value> {
    return {};
}
template <class T, class U>
constexpr auto sum(T, U) noexcept -> cw<(T::value + U::value)> {
    return {};
}
template <class T> struct B {
    friend constexpr auto operator+(B, T) noexcept -> cw<(+T::value)> {
        return {};
    }
};
int main() {
    if (decltype(neg(I{}))::value != -3)
        return 1;
    if (decltype(same(I{}))::value != 3)
        return 2;
    if (decltype(sum(I{}, I{}))::value != 6)
        return 3;
    if (decltype(B<I>{} + I{})::value != 3)
        return 4;
    return 0;
}
