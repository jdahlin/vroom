//% flags -std=c++23
/* [over.over]/1, [expr.ref]/1: a static member function template named through
   an object that is evaluated, in a template too; one of a deduced return type */
template <class T> struct id {};
struct State { int i; };
template <class T> struct V { T t; using value_type = T; };
int call(int (*f)(State &), State &s) { return f(s); }
template <class F> int take(F f, State &s) { return f(s); }
int evaluated = 0;
struct Holder {
    template <class C> static auto size(State &) { return int(sizeof(C)); }
};
Holder &holder()
{
    static Holder one;
    evaluated++;
    return one;
}
template <class C> int through_call(State &s)
{
    auto kept = holder().template size<C>;
    return call(holder().template size<C>, s) + kept(s);
}

int main()
{
    State s{3};
    auto bm = []<class C>(State &state) static {
        using value_type = typename C::value_type;
        C c{};
        state.i += sizeof(value_type);
        return state.i;
    };
    auto reg = [&]<class C>(id<C>) { return call(bm.template operator()<C>, s); };
    auto reg2 = [&]<class C>(id<C>) { return take(bm.template operator()<C>, s); };
    if (reg(id<V<int>>{}) != 7) return 1;
    if (reg2(id<V<char>>{}) != 8) return 2;
    if (call(bm.operator()<V<long long>>, s) != 16) return 3;
    auto size = holder().size<short>;
    if (size(s) != 2 || through_call<int>(s) != 8 || evaluated != 3) return 4;
    return 0;
}
