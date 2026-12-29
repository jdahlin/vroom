// [temp.arg.explicit]/3, [temp.alias]/2: a template template-parameter that
// is specified as an alias template: a call's parameter written with it is
// the type the alias stands for, and arguments are deduced from that.
template <class T> struct Wrapped {
    using result = T;
    T value;
};
template <class R, class... P>
using Pointer = R (*)(typename P::result &&...);
template <class R, class... P> using Plain = R (*)(P...);
template <class T> using To = T *;
template <int...> struct Sequence {};
template <class... T> struct Pair;
template <class A, class B> struct Pair<A, B> {
    A a;
    B b;
};
template <int I, class A, class B> auto &&part(Pair<A, B> &&p)
{
    if constexpr (I == 0)
        return static_cast<A &&>(p.a);
    else
        return static_cast<B &&>(p.b);
}

template <template <class...> class F, class R, class... P, int... I>
R apply(F<R, P...> f, Pair<typename P::result...> &&all, Sequence<I...>)
{
    return f(part<I>(static_cast<Pair<typename P::result...> &&>(all))...);
}
template <template <class...> class F, class R, class... P> struct Call {
    F<R, P...> f;
    R go(Pair<typename P::result...> all)
    {
        return apply<F, R, P...>(
            f, static_cast<Pair<typename P::result...> &&>(all),
            Sequence<0, 1>());
    }
};
template <template <class...> class F, class R, class... P>
int count(F<R, P...>)
{
    return sizeof...(P);
}
template <template <class> class F, class T> int size(F<T>)
{
    return sizeof(T);
}
template <template <class> class F, class... T> int sizes(F<T>...)
{
    return (0 + ... + static_cast<int>(sizeof(T)));
}

template <class T> using Read = const T &;
template <template <class> class F, class T> int read(F<T>)
{
    return sizeof(T);
}
template <class R, class... P> int called(Pointer<R, P...> f, const P &...)
{
    return f(typename P::result(3)...);
}
/* [temp.deduct.call]/6.1: L is left to be deduced from the target */
template <bool B, class R, class L> R made(L &&value)
{
    return static_cast<R>(value + B);
}

static int take(int &&a, char &&b) { return a * 10 + b; }
static int three(int, char, long) { return 0; }

int main()
{
    Call<Pointer, int, Wrapped<int>, Wrapped<char>> call{take};
    if (call.go({4, 2}) != 42)
        return 1;
    if (count<Plain>(three) != 3 || count<Plain, int, int>(three) != 3)
        return 2;
    if (size<To>(static_cast<short *>(nullptr)) != 2)
        return 3;
    if (sizes<To>(static_cast<short *>(nullptr),
                  static_cast<char *>(nullptr)) != 3)
        return 4;
    if (read<Read, long>(3) != sizeof(long))
        return 5;
    if (called<int>(made<true>, Wrapped<long>()) != 4)
        return 6;
    return 0;
}
