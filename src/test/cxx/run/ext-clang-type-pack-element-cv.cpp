// [ext:clang_builtin_templates] __type_pack_element<I, T...> selecting a
// cv-qualified type keeps its cv (libc++'s tuple_element of a
// tuple<const int, ...>, LLVM's unittests)
template <class A, class B> struct same { static constexpr bool value = false; };
template <class A> struct same<A, A> { static constexpr bool value = true; };

template <unsigned I, class... T> using at = __type_pack_element<I, T...>;

int main()
{
    if (!same<__type_pack_element<0, const int, char>, const int>::value)
        return 1;
    if (!same<at<1, int, volatile long>, volatile long>::value)
        return 2;
    const int k = 7;
    __type_pack_element<0, const int &, char> r = k;
    __type_pack_element<0, const int> c = 5;
    return r + c == 12 ? 0 : 3;
}
