/* [abi:mangle.requires-clause] in a member of a partial specialization,
   its parameters and a member alias that names them, as written. */
template <typename D, typename B> constexpr bool w = true;
template <typename T> struct Weak {};
template <typename T> struct Tagged;
template <typename X> struct Tagged<Weak<X>> {
    using This = Weak<X>;
    template <typename U> requires(w<U, This>) int f(U) { return 1; }
    template <typename U> int g(U) requires(w<U, X>) { return 2; }
};
int main()
{
    Tagged<Weak<char>> t;
    return !(t.f(1) + t.g(2) == 3);
}
