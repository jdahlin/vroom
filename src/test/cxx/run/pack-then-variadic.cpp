// [dcl.fct]/22: in `A......` and `A... a...` the first ellipsis is the parameter pack's and the
// second the C variadic function's, as with a comma between them.  libstdc++'s <new> and
// <bits/refwrap.h> declare both forms of each function type.
#include <stdarg.h>
#include <stdio.h>

template <class> struct Which {
    static constexpr int value = 0;
};
template <class R, class... A> struct Which<R(A...)> {
    static constexpr int value = 1;
};
template <class R, class... A> struct Which<R(A......)> {
    static constexpr int value = 2;
};
template <class R, class... A> struct Which<R (*)(A...)> {
    static constexpr int value = 3;
};
template <class R, class... A> struct Which<R (*)(A......)> {
    static constexpr int value = 4;
};
template <class R, class C, class... A> struct Which<R (C::*)(A...)> {
    static constexpr int value = 5;
};
template <class R, class C, class... A> struct Which<R (C::*)(A......)> {
    static constexpr int value = 6;
};
template <class R, class C, class... A> struct Which<R (C::*)(A...) const> {
    static constexpr int value = 7;
};
template <class R, class C, class... A>
struct Which<R (C::*)(A......) const noexcept> {
    static constexpr int value = 8;
};

struct C;
static_assert(Which<int>::value == 0);
static_assert(Which<int(int)>::value == 1);
static_assert(Which<int()>::value == 1);
static_assert(Which<int(int, ...)>::value == 2);
static_assert(Which<int(...)>::value == 2);
static_assert(Which<int (*)(int, char)>::value == 3);
static_assert(Which<int (*)(int, char, ...)>::value == 4);
static_assert(Which<int (C::*)(int)>::value == 5);
static_assert(Which<int (C::*)(int, ...)>::value == 6);
static_assert(Which<int (C::*)(int) const>::value == 7);
static_assert(Which<int (C::*)(int, ...) const noexcept>::value == 8);
static_assert(Which<int (C::*)(int, ...) const>::value == 0);

template <class... A> using Dots = int(A......);
template <class... A> using Comma = int(A..., ...);
template <class... A> using References = int(A &......);
template <class... A> using Pack = int(A...);
static_assert(__is_same(Dots<int, char>, int(int, char, ...)));
static_assert(__is_same(Dots<>, int(...)));
static_assert(__is_same(Comma<int>, Dots<int>));
static_assert(__is_same(References<int>, int(int &, ...)));
static_assert(__is_same(Pack<int>, int(int)));
static_assert(!__is_same(int(int), int(int...)));

template <class R, class... A> int overloaded(R (*)(A...))
{
    return 1;
}
template <class R, class... A> int overloaded(R (*)(A......))
{
    return 2;
}

template <class... A> int sum(int count, A... named...)
{
    int total = (0 + ... + named);
    va_list rest;

    va_start(rest, count);
    va_end(rest);
    return total + count;
}
static_assert(__is_same(decltype(sum<int, int>), int(int, int, int, ...)));

int fixed(int, char)
{
    return 0;
}

int main()
{
    printf("%d %d\n", overloaded(fixed), overloaded(printf));
    /* (called by its name, 4000 would be deduced as the pack's third) */
    int (*exactly)(int, int, int, ...) = sum<int, int>;
    printf("%d %d\n", sum<int, int>(1, 20, 300, 4000), exactly(1, 20, 300, 4000));
    return 0;
}
