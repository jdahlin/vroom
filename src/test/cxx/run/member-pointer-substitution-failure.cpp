// A member pointer as the object of a call or member access, and a function
// as the right operand of .*, are substitution failures, not errors; .* and
// ->* in a return type's decltype are mangled as ds and pm
extern "C" int printf(const char *, ...);

struct S { int n; int get() const { return n; } };
struct C { int operator()(int x) const { return x + 1; } };

template <int N> struct pri : pri<N - 1> {};
template <> struct pri<0> {};

template <class F, class V> auto call(F f, V v, pri<2>) -> decltype(f.get(v)) { return f.get(v); }
template <class F, class V> auto call(F f, V v, pri<1>) -> decltype(v.*f) { return v.*f; }
template <class F, class V> auto call(F f, V v, pri<0>) -> decltype(f(v)) { return f(v); }

template <class T, class M> auto dot(T &t, M m) -> decltype(t.*m) { return t.*m; }
template <class T, class M> auto arrow(T *t, M m) -> decltype(t->*m) { return t->*m; }

int main()
{
    S s{7};
    int member = call(&S::n, s, pri<2>());
    int functor = call(C(), 4, pri<2>());
    printf("%d %d %d %d\n", member, functor, dot(s, &S::n), arrow(&s, &S::n));
    return 0;
}
