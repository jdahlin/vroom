/* cxx-run-flags: -std=c++20 */
// [expr.const]/5.3, [temp.inst]/4: a class instantiated while an implicit
// constructor is defined (a constraint in a default member initializer names
// it) has a constexpr static data member, whose initializer needs the
// definitions of the constructor template and of the functions in its
// constraint then, not when the implicit one is used (libstdc++'s std::pair)
template <class A, class B> struct Pair {
    A first;
    B second;
    template <class U, class V> static constexpr bool able()
    {
        return __is_constructible(A, U) && __is_constructible(B, V);
    }
    template <class U, class V> static constexpr bool quiet()
    {
        return __is_nothrow_constructible(A, U);
    }
    template <class U = A, class V = B>
        requires(able<U, V>())
    constexpr Pair(U &&u, V &&v) noexcept(quiet<U, V>())
        : first(static_cast<U &&>(u)), second(static_cast<V &&>(v))
    {
    }
};
template <int I> struct Key { static constexpr int value = I; };
template <class... K> struct Keywords {
    static constexpr auto tuple = Pair<Key<1>, Key<2>>{Key<1>{}, Key<2>{}};
    static consteval bool valid(auto k) { return k.value < 3; }
};
template <class K, class List> concept ValidKeyword = List::valid(K());
struct Width {
    int value;
    template <ValidKeyword<Keywords<Key<0>, Key<1>, Key<2>>> K> Width(K k) : value(k.value + 40) {}
};
struct Section { struct Row { Width width{Key<1>{}}; }; int rows = 0; };
int main() { Section::Row s; return s.width.value - 41; }
