/* Shapes harfbuzz's headers need. */

/* a defaulted nullptr argument of a dependent pointer type, mangled */
template <bool B> struct enable {};
template <> struct enable<true> { typedef void type; };
template <class T, class V> struct same { static constexpr bool value = true; };
struct It { typedef int item_t; int v; };
template <class I, class P,
          typename enable<(same<I, typename I::item_t>::value)>::type * = nullptr>
struct Mapped { I i; };
template <class P> struct Factory {
    template <class I> Mapped<I, P> operator()(I i) { return Mapped<I, P>{i}; }
};

/* .* with a right operand that is no member pointer is a substitution
   failure */
template <int N> struct priority : priority<N - 1> {};
template <> struct priority<0> {};
struct invoker {
    template <class A, class T>
    auto call(A &&a, priority<1>, T &v) const -> decltype(v.*a) { return v.*a; }
    template <class A, class T>
    auto call(A &&a, priority<0>, T &v) const -> decltype(a(v)) { return a(v); }
};

/* conversion function templates that yield classes only give no built-in
   candidate for a subscript */
template <class A, class B> struct pair {
    A first;
    template <class C, class D> operator pair<C, D>() { return pair<C, D>{first}; }
};
struct index_of {
    template <class F, class V>
    auto get(F &&f, V &&v, priority<1>) const -> decltype(f[v]) { return f[v]; }
    template <class F, class V>
    auto get(F &&f, V &&v, priority<0>) const -> decltype(f(v)) { return f(v); }
};

static int twice(int x) { return 2 * x; }
static int first_of(pair<int, int> p) { return p.first; }

int main()
{
    Factory<int> f;
    if (f(It{3}).i.v != 3)
        return 1;
    int x = 21;
    if (invoker().call(twice, priority<1>(), x) != 42)
        return 2;
    pair<int, int> p{7};
    if (index_of().get(first_of, p, priority<1>()) != 7)
        return 3;
    return 0;
}
