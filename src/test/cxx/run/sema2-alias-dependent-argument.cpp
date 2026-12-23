/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.alias]/2, [temp.param]/8: an alias template's parameter given a
// dependent argument is still a prvalue to the operators of its
// defining-type-id (std::function's decay, which no constructor got past)
template <bool B> struct chosen { static constexpr int value = 2; };
template <> struct chosen<true> { static constexpr int value = 1; typedef void type; };
template <class F> struct no { static constexpr bool value = false; };
template <class F> struct three { static constexpr int value = 3; };
template <bool Self> using Not = chosen<!Self>;
template <bool B> using Cast = chosen<bool(B)>;
template <int N> using Next = chosen<N + 1 == 4>;
template <class F> int negated(F) { return Not<no<F>::value>::value; }
template <class F> int cast(F) { return Cast<no<F>::value>::value; }
template <class F> int added(F) { return Next<three<F>::value>::value; }
template <class Sig> struct function;
template <class R, class... A> struct function<R(A...)> {
    template <class F, bool Self = no<F>::value>
    using Decay = chosen<!Self>;
    template <class F, class D = Decay<F>> int made(F) { return D::value; }
};
/* ... and a value-dependent one, of a variable template (std::variant's
   accepted type) */
typedef decltype(sizeof 0) size_t;
template <class T> constexpr size_t index_of = 1;
template <class... Ts> struct variant {
    template <size_t N, class = typename chosen<(N < sizeof...(Ts))>::type>
    using at = __type_pack_element<N, Ts...>;
    template <class T, class J = at<index_of<T>>> variant(T &&) : n(sizeof(J)) {}
    int n;
};
int main()
{
    variant<char, long> converted = 2L;
    if (converted.n != sizeof(long))
        return 2;
    function<int()> f;
    return negated(1) == 1 && cast(1) == 2 && added(1) == 1 && f.made(1) == 1
               ? 0
               : 1;
}
