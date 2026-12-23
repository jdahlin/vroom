/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.match.class.deduct]/1: the constraints of a constructor name a member of its class template: that of the specialization deduced (libc++ tuple) */
template <bool, class T = void> struct EnableIf {};
template <class T> struct EnableIf<true, T> {
    using type = T;
};
template <bool B, class T = void>
using enable = typename EnableIf<B, T>::type;
template <class... T> struct Tuple {
    int by;
    static constexpr int size = sizeof...(T);
    static constexpr bool all(bool b)
    {
        return b;
    }
    template <class... U> struct Takes {
        static constexpr bool value = sizeof...(U) == size;
    };
    template <template <class...> class Check = Takes,
              enable<Check<T...>::value && size != 0, int> = 0>
    Tuple(const T &...) : by(1)
    {
    }
    template <class... U,
              enable<Takes<U...>::value && all(size == 2), int> = 0>
    Tuple(U &&...) : by(2)
    {
    }
    template <class U>
        requires(size == 1 && all(sizeof(U) == 8))
    Tuple(U *) : by(3)
    {
    }
};
template <class... T> Tuple(T...) -> Tuple<T...>;
int main()
{
    int i = 1;
    Tuple two{i, 2L};
    Tuple one{'c'};
    Tuple pointer{&i};
    static_assert(__is_same(decltype(two), Tuple<int, long>));
    static_assert(__is_same(decltype(one), Tuple<char>));
    static_assert(__is_same(decltype(pointer), Tuple<int *>));
    return !(two.by == 2 && one.by == 1 && pointer.by == 1);
}
