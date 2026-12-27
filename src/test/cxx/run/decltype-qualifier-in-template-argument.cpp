/* cxx-run-flags: -std=c++20 */
/* [expr.prim.id.qual], [temp.arg]/2: decltype(e)::T::x in a template-argument-list, whose first tokens are a
   decltype-specifier and are no whole type */
template <class T, T V> struct Constant {
    static constexpr T value = V;
};
template <class T> struct Identity {
    using type = T;
};
struct Table {
    struct Type {
        static constexpr unsigned tag = 7;
    };
    using T = Type;
    using type = int;
    static constexpr int value = 3;
    template <class U> struct Rebound {
        using type = U;
        static constexpr int v = 4;
    };
    int get() const { return 5; }
};
struct Face {
    Table table;
};
Table a;
Identity<decltype(a)::type>::type x = 1;
Identity<decltype(a)::type *>::type p = &x;
Constant<int, decltype(a)::value> y;
Identity<decltype(a)::Rebound<long>>::type z;
Constant<int, decltype(a)::Rebound<int>::v> w;
template <class F> auto tag(F *f, Constant<unsigned, decltype(f->table)::T::tag>) { return f->table.get(); }
template <class F> int more(F f, Constant<bool, (decltype(f)::value > 2)>, Constant<int, decltype(f)::value + 1>)
{
    return f.get() + 1;
}
int main()
{
    Face face;
    static_assert(sizeof(decltype(z)::type) == sizeof(long));
    if (tag(&face, Constant<unsigned, 7>()) != 5 || more(a, Constant<bool, true>(), w) != 6)
        return 1;
    return *p != 1 || y.value != 3;
}
