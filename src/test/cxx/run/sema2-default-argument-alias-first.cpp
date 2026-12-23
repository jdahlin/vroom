/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct]/8, [temp.alias]/2: in a default template argument, what an
   alias template requires of its arguments is checked before what it stands
   for is formed: an index past the pack is a deduction failure, not an
   error of the class it would name */
template <bool B, class T = void> struct Enable {
};
template <class T> struct Enable<true, T> {
    using type = T;
};
template <unsigned long N, class... T> struct Nth {
    using type = __type_pack_element<N, T...>;
};

template <class... T> struct V {
    template <class U> static constexpr unsigned long index = -1;
    template <unsigned long N,
              class = typename Enable<(N < sizeof...(T))>::type>
    using To = typename Nth<N, T...>::type;
    template <class U> using Accepted = To<index<U>>;

    template <class U, class J = Accepted<U>> static char through(U);
    static int through(...);
    template <class U, class J = To<index<U>>> static char direct(U);
    static int direct(...);
};

int main()
{
    if (sizeof(V<int>::through(1)) != sizeof(int))
        return 1;
    if (sizeof(V<int>::direct(1)) != sizeof(int))
        return 2;
    return 0;
}
