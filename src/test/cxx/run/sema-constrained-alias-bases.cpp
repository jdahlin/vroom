/* cxx-run-flags: -std=c++20 */
/* sema: [temp.names]/7: a constrained alias template with dependent
   arguments in a base-clause */
extern "C" int printf(const char *, ...);

template <class T>
concept HasX = requires(T &t) { t.x; };
template <HasX T> using X = decltype(T::x);
template <class A, class B> struct Base {
    B b;
};
template <class V> struct Derived : Base<V, X<V>> {
    struct Inner : Base<Derived, X<V>> {
    };
};
template <class V>
    requires HasX<V>
struct Derived<V *> : Base<int, X<V>>, Base<V, X<V> *> {
};
struct Q {
    char x;
};

int main()
{
    Derived<Q> d{{'a'}};
    Derived<Q>::Inner i{{'b'}};
    Derived<Q *> p{{'c'}, {&d.b}};
    Base<int, char> &first = p;
    printf("%c%c%c%d\n", d.b, i.b, first.b,
           static_cast<int>(sizeof(p) / sizeof(void *)));
}
