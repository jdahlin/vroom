/* cxx-run-flags: -std=c++20 -fsema2 */
// [abi:mangle.function-param]: a function template's parameters named in
// its trailing return type, in another parameter's type and in its trailing
// requires-clause, alone and inside requires-expressions
template <int> struct I {
};
template <class T> T conv(T);
struct M {
    int a;
    int g(int)
    {
        return 1;
    }
};
template <class T> auto ret(T t) -> decltype(conv(t))
{
    return t;
}
template <class T, class U> auto two(T, const U u) -> decltype(conv(u))
{
    return u;
}
template <class T> int par(T, I<sizeof(conv(T()))> *)
{
    return 3;
}
template <class T> int later(T t, I<sizeof(conv(t))> *)
{
    return 4;
}
template <class T> auto mem(T t) -> decltype(t.a)
{
    return t.a;
}
template <class T> auto call(T &t) -> decltype(t.g(1))
{
    return t.g(1);
}
template <class... T> auto pack(T... t) -> decltype((conv(t) + ...))
{
    return (t + ...);
}
template <class F, class... T>
auto inv(F f, T &&...t) -> decltype(f(conv(t)...))
{
    return f(t...);
}
template <class T>
int con(T t)
    requires(sizeof(conv(t)) > 1)
{
    return 7;
}
template <class T>
int con(T t)
    requires(sizeof(conv(t)) == 1)
{
    return 8;
}
template <class T> auto req(T t) -> I<requires { conv(t); }>
{
    return {};
}
template <class T> auto reqp(T t) -> I<requires(T v) { conv(t + v); }>
{
    return {};
}
template <class T> struct S {
    T x;
    template <class U> auto f(U u) -> decltype(u + x)
    {
        return u + x;
    }
    template <class U> auto g(T t, U u) -> decltype(u + t)
    {
        return u + t;
    }
};
int fn(int a, int b)
{
    return a - b;
}
int main()
{
    M m{5};
    S<int> s{6};
    if (ret(1) != 1 || two(1, 2) != 2 || mem(m) != 5 || call(m) != 1)
        return 1;
    if (par(1, static_cast<I<4> *>(nullptr)) != 3 ||
        later(1, static_cast<I<4> *>(nullptr)) != 4)
        return 2;
    if (pack(1, 2) != 3 || inv(fn, 5, 2) != 3)
        return 3;
    if (con(1) != 7 || con('a') != 8)
        return 4;
    req(1);
    reqp(1);
    if (s.f(1) != 7 || s.g(1, 2L) != 3)
        return 5;
    return 0;
}
