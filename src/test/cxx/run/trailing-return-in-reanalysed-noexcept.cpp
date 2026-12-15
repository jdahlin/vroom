/* cxx-run-flags: -std=c++11 */
/* [dcl.fct]/2, [temp.inst]: a function template with a trailing return type
   (libstdc++'s __and_fn) named by a member's noexcept-specifier, which a
   member of a class template specialization has analysed again for its
   definition, has the trailing return type, not auto. */
struct Yes { static constexpr bool value = true; };
struct No { static constexpr bool value = false; };
template <class B> auto test(int) -> Yes;
template <class B> auto test(...) -> No;
template <class T0> struct L {};
template <class H> struct Holder {
    template <bool N = true> static constexpr bool nothrow_move() { return decltype(test<H>(0))::value; }
    Holder() {}
    Holder(Holder &&) noexcept(nothrow_move()) {}
};
int main()
{
    Holder<L<int>> a;
    Holder<L<int>> b(static_cast<Holder<L<int>> &&>(a));
    static_assert(noexcept(Holder<L<int>>(static_cast<Holder<L<int>> &&>(*static_cast<Holder<L<int>> *>(nullptr)))), "");
    (void)b;
    return 0;
}
