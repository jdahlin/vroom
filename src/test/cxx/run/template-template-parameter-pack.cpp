/* [temp.variadic]/1: template template-parameter packs: declared, deduced by
   partial specializations, expanded into template-argument-lists, ordered
   ([temp.class.order]) (V8, src/base/template-meta-programming/list.h) */
extern "C" int printf(const char *, ...);
template <typename T> struct A { static constexpr int v = 1; };
template <typename T> struct B { static constexpr int v = 2; };
template <typename T> struct C { static constexpr int v = 3; };
template <template <typename> typename...> struct list1 {};
template <typename L> struct length;
template <template <typename> typename... Ts> struct length<list1<Ts...>> {
    static constexpr int value = sizeof...(Ts);
};
template <int I, template <typename> typename T, typename L> struct index_of;
template <int I, template <typename> typename T, template <typename> typename Head,
          template <typename> typename... Tail>
struct index_of<I, T, list1<Head, Tail...>> : index_of<I + 1, T, list1<Tail...>> {};
template <int I, template <typename> typename T, template <typename> typename... Tail>
struct index_of<I, T, list1<T, Tail...>> { static constexpr int value = I; };
template <int I, template <typename> typename T>
struct index_of<I, T, list1<>> { static constexpr int value = -1; };
template <typename L, template <typename> typename... Ts> struct append;
template <template <typename> typename... Us, template <typename> typename... Ts>
struct append<list1<Us...>, Ts...> { using type = list1<Us..., Ts...>; };
template <template <template <typename> typename, typename> typename F, typename T, typename L>
struct fold;
template <template <template <typename> typename, typename> typename F, typename T,
          template <typename> typename Head, template <typename> typename... Tail>
struct fold<F, T, list1<Head, Tail...>> {
    using type = typename F<Head, typename fold<F, T, list1<Tail...>>::type>::type;
};
template <template <template <typename> typename, typename> typename F, typename T>
struct fold<F, T, list1<>> { using type = T; };
template <typename...> struct list {};
template <template <typename> typename X, typename Acc> struct wrap { using type = X<Acc>; };
template <template <typename> typename... Ts> int count(list1<Ts...>) { return sizeof...(Ts); }
template <typename T, template <typename> typename... Ts> int sum() { return (Ts<T>::v + ... + 0); }
/* [temp.alias]/2: forwarded through an alias */
template <template <typename> typename... Ts> using alias = list1<Ts...>;
template <template <typename> typename... Ts> int through(alias<Ts...>) { return sizeof...(Ts); }
int main()
{
    printf("%d\n", through(alias<A, B>()));
    printf("%d %d\n", count(list1<A, B, C>{}), sum<int, A, B, C>());
    using L = append<list1<A, B>, C>::type;
    printf("%d %d %d\n", length<L>::value, index_of<0, C, L>::value, index_of<0, A, list1<B>>::value);
    printf("%d\n", fold<wrap, int, L>::type::v);
    return 0;
}
