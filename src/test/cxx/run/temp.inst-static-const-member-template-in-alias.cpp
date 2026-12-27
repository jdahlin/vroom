/* A static data member template that is const, not constexpr, has its
   initializer in the class, where it is only declared ([class.static.data]/4).
   One first named in an unevaluated operand is initialized when its value is
   asked for: QtFuture::connect's
   ArgResolver<F>::template CanInvokeWithArgs<Class, F>. */
template <bool B> struct EnableIf {
};
template <> struct EnableIf<true> {
    using type = int;
};
template <bool B> using Enabled = typename EnableIf<B>::type;

struct Plain {
    template <class C, class F> static const bool can = sizeof(F) == 2;
    template <class T> static const int size = sizeof(T);
};
template <class A> struct Arguments {
    template <class C, class F> static const bool can = sizeof(F) == sizeof(A);
};
template <class C, class F>
using Invocable = Enabled<Arguments<short>::template can<C, F>>;

template <class S, class G, class = Enabled<Plain::can<S, G>>>
int plain(S *, G)
{
    return 1;
}
template <class S> int plain(S *, ...)
{
    return 2;
}
template <class S, class G, class = Invocable<S, G>> int member(S *, G)
{
    return 3;
}
template <class S> int member(S *, ...)
{
    return 4;
}
template <int N> struct Number {
    static constexpr int value = N;
};
template <class T> using SizeOf = Number<Plain::size<T>>;

struct Partial {
    template <class T> static const int which = 1;
    template <class T> static const int which<T *> = 2;
};
template <class T> using Which = Number<Partial::which<T>>;

int main()
{
    int x = 0;
    if (plain(&x, short(1)) != 1 || plain(&x, 'a') != 2)
        return 1;
    if (member(&x, short(1)) != 3 || member(&x, 'a') != 4)
        return 2;
    if (SizeOf<char[7]>::value != 7)
        return 3;
    if (Which<int>::value != 1 || Which<int *>::value != 2)
        return 4;
    return 0;
}
