/* [temp.over.link]/5, [abi:expressions]: an argument naming a member alias or
   a pack of the enclosing class template is another one in each instantiation
   of the class (two std::variant's emplace) */
/* cxx-run-flags: -std=c++17 */
template <bool B, class T = void> struct en {};
template <class T> struct en<true, T> { using type = T; };
template <bool B, class T = void> using en_t = typename en<B, T>::type;
template <class T, class... A> inline constexpr bool isc = sizeof(T) == 1;
template <unsigned long N, class T, class... R>
struct Nth { using type = typename Nth<N - 1, R...>::type; };
template <class T, class... R> struct Nth<0, T, R...> { using type = T; };
template <unsigned long N, class... T>
using Nth_t = typename Nth<N, T...>::type;
template <class... Ts> struct V {
    template <unsigned long N> using to = typename Nth<N, Ts...>::type;
    template <unsigned long N, class... A>
    en_t<isc<to<N>, A...>, int> alias(A...) { return 1; }
    template <unsigned long N, class... A>
    en_t<isc<typename Nth<N, Ts...>::type, A...>, int> spelled(A...)
    {
        return 2;
    }
    template <unsigned long N, class... A>
    en_t<isc<Nth_t<N, Ts...>, A...>, int> outer(A...) { return 4; }
};
struct Small {};
template <class X> int sum(X x)
{
    return x.template alias<1>(1) + x.template spelled<1>(1) +
           x.template outer<1>(1);
}

int main()
{
    V<int, char> v;
    V<long, Small, short> w;
    return !(sum(v) == 7 && sum(w) == 7);
}
