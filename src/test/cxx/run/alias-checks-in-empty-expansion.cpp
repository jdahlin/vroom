/* [temp.variadic]/5, /7: an alias inside an expansion's pattern is substituted once for each element: for
   none it asks nothing, though it names no pack of its own (Chromium's ParameterPack<>::IsAllSameType). */
template<class...> struct tuple {};
template<unsigned long I, class T> struct element;
template<unsigned long I, class... T> struct element<I, tuple<T...>> { using type = __type_pack_element<I, T...>; };
template<unsigned long I, class T> using element_t = typename element<I, T>::type;
template<class A, class B> inline constexpr bool same = __is_same(A, B);
template<class T> concept integral = __is_integral(T);
template<class T> requires integral<T> using id = T;
template<class... T> constexpr int count(T... each) { return (0 + ... + each); }
template<bool...> struct bools {};

template<class... T> struct pack {
    template<unsigned long I> using nth = element_t<I, tuple<T...>>;
    using list = bools<same<nth<0>, T>...>;
    static constexpr bool fold = (same<nth<0>, T> && ...);
    static constexpr int call = count(same<nth<0>, T>...);
    static constexpr int braced[1 + sizeof...(T)] = {same<nth<0>, T>..., 5};
    template<int... I> static constexpr int values = (0 + ... + (I + int(sizeof(nth<0>))));
};
template<class U, class... T> constexpr int constrained(T... each) { return (0 + ... + (each + id<U>(1))); }
template<class U, int... I> constexpr int of_values() { return (0 + ... + (I + id<U>(1))); }

int main()
{
    if (!pack<>::fold || pack<>::call != 0 || pack<>::braced[0] != 5 || pack<>::values<> != 0)
        return 1;
    if (!__is_same(pack<>::list, bools<>) || !__is_same(pack<int, long>::list, bools<true, false>))
        return 2;
    if (pack<int, long>::fold || !pack<int, int>::fold || pack<int, long, int>::call != 2)
        return 3;
    if (pack<int, long>::values<1, 2> != 11)
        return 4;
    if (constrained<float>() != 0 || constrained<int>(1, 2) != 5 || of_values<float>() != 0 ||
        of_values<int, 3, 4>() != 9)
        return 5;
    return 0;
}
