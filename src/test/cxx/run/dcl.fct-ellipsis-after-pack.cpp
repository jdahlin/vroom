// [dcl.fct]/22: an ellipsis without a comma after a parameter that is a pack already is the clause's: `A......` is
// `A..., ...`.  libstdc++ 14's <new> and <bits/refwrap.h> overload and specialize on it.
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;

template <class... A> struct Types {
    using Pack = int(A...);
    using Adjoining = int(A......);
    using Comma = int(A..., ...);
    using Second = int(char, A......);
};
static_assert(same<Types<int>::Adjoining, int(int, ...)>);
static_assert(same<Types<int>::Adjoining, Types<int>::Comma>);
static_assert(same<Types<int>::Second, int(char, int, ...)>);
static_assert(same<Types<>::Adjoining, int(...)>);
static_assert(!same<Types<int>::Pack, Types<int>::Adjoining>);

template <class T> struct Kind;
template <class R, class... A> struct Kind<R(A...)> {
    static constexpr int value = 1;
};
template <class R, class... A> struct Kind<R(A......)> {
    static constexpr int value = 2;
};

template <class R, class... A> int kind(R (*)(A...))
{
    return 1;
}
template <class R, class... A> int kind(R (*)(A......))
{
    return 2;
}

int sum(int count, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, count);
    int total = 0;
    while (count--)
        total += __builtin_va_arg(list, int);
    __builtin_va_end(list);
    return total;
}
int one(int x)
{
    return x;
}

/* a named pack, then the ellipsis */
template <class... A> int named(int count, A... pack...);
static_assert(same<decltype(named<char>), int(int, char, ...)>);

/* `auto`: the one ellipsis is the pack's */
int packed(auto... x)
{
    return static_cast<int>(sizeof...(x));
}

int main()
{
    if (Kind<int(int)>::value != 1 || Kind<int(int, ...)>::value != 2)
        return 1;
    if (kind(one) != 1 || kind(sum) != 2)
        return 2;
    if (sum(3, 1, 2, 3) != 6)
        return 3;
    if (packed(1, 'a', 2.0) != 3)
        return 4;
    return 0;
}
