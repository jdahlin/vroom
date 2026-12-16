/* [over.ics.rank]/3.3: conversions by different functions do not rank, the
   call is ambiguous: false in a requires-expression, not a refusal */
/* cxx-run-flags: -std=c++20 */
struct View { int n; };
struct Sum { int n; Sum(View v) : n(v.n + 10) {} };
struct Other { int n; Other(View v) : n(v.n + 20) {} };
template <class... F> struct Overloaded : F... { using F::operator()...; };
template <class... F> Overloaded(F...) -> Overloaded<F...>;
template <class F, class V> int call(F f, V v)
{
    if constexpr (requires { f(v); })
        return f(v);
    else
        return -f(Sum(v));
}
int main()
{
    Overloaded both{[](Sum s) { return s.n; }, [](Other o) { return o.n; }};
    Overloaded one{[](Sum s) { return s.n; }, [](int *) { return 0; }};
    return !(call(both, View{1}) == -11 && call(one, View{2}) == 12);
}
