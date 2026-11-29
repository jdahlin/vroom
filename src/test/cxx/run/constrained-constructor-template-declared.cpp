/* [temp.constr.decl]: constrained constructor templates declared in the
   class and defined outside it (V8's PropertyKey); deduction checks the
   constraints ([temp.deduct]/5) */
template <class T> struct Name { T v; };
template <class T> struct Other { T v; };
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;
struct Key {
    template <template <class> class H>
        requires(same<H<int>, Name<int>>)
    Key(H<int> n);
    template <template <class> class H>
        requires(!same<H<int>, Name<int>>)
    Key(H<int> n);
    template <class T, template <class> class H>
        requires(same<H<T>, Name<T>>)
    Key(H<T> k, bool *s);
    template <class T> requires(sizeof(T) > 4) explicit Key(T);
    Key(int x) : v(x) {}
    int v;
};
template <template <class> class H>
    requires(same<H<int>, Name<int>>)
Key::Key(H<int> n) : v(n.v) {}
template <template <class> class H>
    requires(!same<H<int>, Name<int>>)
Key::Key(H<int> n) : v(n.v + 100) {}
template <class T, template <class> class H>
    requires(same<H<T>, Name<T>>)
Key::Key(H<T> k, bool *s) : v(static_cast<int>(k.v)) { *s = true; }
template <class T> requires(sizeof(T) > 4) Key::Key(T t) : v(static_cast<int>(t) + 7) {}
int main() {
    Name<int> n{1};
    Other<int> o{2};
    bool s = false;
    Name<char> c{5};
    Key a(n), b(o), d(c, &s), e(1.0), f(3);
    if (a.v != 1) return 1;
    if (b.v != 102) return 2;
    if (d.v != 5 || !s) return 3;
    if (e.v != 8) return 4;
    if (f.v != 3) return 5;
    return 0;
}
