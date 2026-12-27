// [dcl.fct]/22: `T... ...` and `T......`: the first ellipsis is the parameter
// pack's, the second one the function's
// (libstdc++'s <functional> has it)

template <class T> struct Kind {
    static constexpr int value = 0;
};
template <class R, class... A> struct Kind<R(A...)> {
    static constexpr int value = 1;
};
template <class R, class... A> struct Kind<R(A......)> {
    static constexpr int value = 2;
};
template <class R, class... A> struct Kind<R (*)(A...) noexcept> {
    static constexpr int value = 3;
};
template <class R, class... A> struct Kind<R (*)(A... ...) noexcept> {
    static constexpr int value = 4;
};
static_assert(Kind<int(int)>::value == 1);
static_assert(Kind<int(int, ...)>::value == 2);
static_assert(Kind<int (*)(int) noexcept>::value == 3);
static_assert(Kind<int (*)(int, ...) noexcept>::value == 4);

template <class... A> struct Types {
    using Plain = int(A...);
    using References = int(A &&......);
    using Second = int(char, A... ...);
};
static_assert(__is_same(Types<int>::Plain, int(int)));
static_assert(__is_same(Types<int>::References, int(int &&, ...)));
static_assert(__is_same(Types<int>::Second, int(char, int, ...)));

template <class... A> int sum(A... named...)
{
    return (0 + ... + named);
}

int behind(auto... named...)
{
    return sizeof...(named);
}

int main()
{
    int (*two)(int, int, ...) = sum<int, int>;
    if (two(2, 3, 4, 5) != 5)
        return 1;
    if (sum(1, 2, 3) != 6)
        return 2;
    if (behind(1, 2, 3) != 3)
        return 3;
    return 0;
}
