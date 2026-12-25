/* cxx-run-flags: -std=c++20 -fno-sema2 */
/* [ext:clang_predefined_names] __PRETTY_FUNCTION__ of a lambda in a variadic
   template: a parameter that expands the template's pack (int (*)(A...),
   P<A...>) prints with its elements, a generic lambda's own as written.  Such
   a function was refused, and assert reaches it */
extern "C" int puts(const char *);
template <class... T> struct P {};
#define S puts(__PRETTY_FUNCTION__)
template <class... A> void f(A... a)
{
    [](auto x, int (*p)(A...)) { S; }(1, [](A...) -> int { return 3; });
    [](auto x, P<A...> p) { S; }(1, P<A...>());
    [](auto x, const P<A...> p) { S; }(1, P<A...>());
    [](auto x, void (*)(A...)) { S; }(1, nullptr);
    [](auto x, const P<A> &...p) { S; }(1, P<A>()...);
    [](auto x, P<A> *...) { S; }(1, (P<A> *)nullptr...);
    [](auto x, int (*...p)(A)) { S; }(1, (int (*)(A))nullptr...);
    [](auto x, int (*p)(A..., ...)) { S; }(1, nullptr);
    [](auto x, int (*p)(...), A... b) { S; }(1, nullptr, a...);
    [](auto x, P<A...> (&r)[2]) { P<P<A...>> q; S; }(1, *new P<A...>[1][2]);
    [](auto x, P<P<A>...> y, int z = 3) { S; }(1, P<P<A>...>());
    [](auto x) { [](A..., P<A...>) { S; }(A()..., P<A...>()); }(1);
}
template <class T> void g(T t)
{
    [](auto x, P<T, int> y, const T &z, P<T> *const w) { S; }(1, P<T, int>(), t, nullptr);
}
int main()
{
    f(1, 'c'); f(2); f(); g(3); g("s");
    []<class... T>(P<T>... p) { S; }(P<int>(), P<char>());
    []<class... T>(T *...) { S; }((int *)nullptr);
    []<class... T>(T... t) { [](T...) { S; }(t...); [](T... u) { S; }(t...); [](P<T...>) { S; }(P<T...>()); }(1, 'c');
    return 0;
}
