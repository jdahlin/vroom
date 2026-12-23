/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.constr.atomic], [class.access]/1: what a member template's
// constraints name is checked as its declaration does
template <class... C> constexpr bool all = (C::value && ...);
template <class A, class B> struct same_size {
    static constexpr bool value = sizeof(A) == sizeof(B);
};
template <class... E> class Tup
{
    template <class... U> static consteval bool constructible()
    {
        if constexpr (sizeof...(U) == sizeof...(E))
            return all<same_size<E, U>...>;
        else
            return false;
    }

  public:
    int picked = 0;
    template <class... U>
        requires(constructible<U...>())
    Tup(U &&...) : picked(1)
    {
    }
    Tup(...) : picked(2) {}
};
template <class E> class One
{
    template <class U> static constexpr bool small() { return sizeof(U) == 1; }

  public:
    template <class U>
        requires(small<U>())
    static int size(U)
    {
        return 1;
    }
    static int size(...) { return 2; }
};

int main()
{
    Tup<int, long long> a(1, 2LL), b(1, 2);
    if (a.picked != 1 || b.picked != 2)
        return 1;
    return One<int>::size('a') == 1 && One<int>::size(1) == 2 ? 0 : 2;
}
