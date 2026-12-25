/* cxx-run-flags: -std=c++17 -fsema2 */
// [temp.inst]/2: the return type of a constructor template's implicit guide
// (Tuple<>, its class's pack deduced empty) is named, not instantiated: the
// declared guide is chosen, and Tuple<>'s base is an undefined class
template <class... T> struct Impl;
template <class H> struct Impl<H> {
    H head;
};
template <class H, class... T> struct Impl<H, T...> {
    H head;
    Impl<T...> tail;
};
template <class... T> struct Tuple : Impl<T...> {
    template <class... U>
    constexpr Tuple(U &&...u) : Impl<T...>{static_cast<U &&>(u)...}
    {
    }
};
template <class... U> Tuple(U...) -> Tuple<U...>;
int main()
{
    constexpr Tuple one{1};
    Tuple two(2, 'c');
    static_assert(sizeof(two) == 2 * sizeof(int));
    return one.head - 1 + two.head - 2 + two.tail.head - 'c';
}
