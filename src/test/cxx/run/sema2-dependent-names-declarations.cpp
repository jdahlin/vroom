/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.base.init], [namespace.udecl], [class.friend], [temp.arg.template],
   [temp.dep.candidate], [temp.nondep]: dependent names in declarations, and
   names bound at the definition */
struct Lib {
    struct Base {
        Base(int v) : v(v) {}
        int v;
        int get() const { return v; }
        operator long() const { return v * 2L; }
        int operator-() const { return -v; }
        enum K { k = 4 };
    };
    template <class U> struct Holder {
        Holder(U u) : u(u) {}
        U u;
    };
    static Base object;
    template <class U> using Alias = Holder<U>;
    struct Friend { static int peek(); };
    static int peeker();
};
Lib::Base Lib::object{1};

/* D1, D2: qualified, template-id and decltype base-specifiers */
template <class T> struct Qualified : T::Base {
    Qualified(int v) : T::Base(v) {}
};
template <class T> struct TemplateId : T::template Holder<int> {
    TemplateId(int v) : T::template Holder<int>(v) {}
};
template <class T> struct Decltype : decltype(T::object) {
    using Of = decltype(T::object);
    Decltype(int v) : Of(v) {}
};
/* D3, D5 */
template <class T> struct Using : private T::Base {
    using typename T::Base::K;
    using T::Base::Base;
    using T::Base::get;
    using T::Base::operator long;
    using T::Base::operator-;
    using T::Base::k;
};
template <class... Ts> struct Pack : Ts... {
    using Ts::get...;
};
struct G1 { int n = 3; int get(int) const { return n; } };
struct G2 { int m = 4; int get() const { return m; } };
template <class T> struct ByDecltype : decltype(T::object) {
    ByDecltype(int v) : decltype(T::object)(v) {}
};
/* D4 */
template <class T> class Secret {
    friend typename T::Friend;
    friend int T::peeker();
    static constexpr int hidden = 13;
};
int Lib::Friend::peek() { return Secret<Lib>::hidden; }
int Lib::peeker() { return Secret<Lib>::hidden + 1; }
/* N1, N2 */
template <class T> struct Unary { using type = T; };
template <template <class> class TT> struct Apply { typename TT<int>::type a = 1; };
struct Names { template <class U> struct X { using type = U; }; };
template <class T> int dependent_template_argument()
{
    Apply<T::template X> a;
    return a.a;
}
template <class T, template <class> class TT = T::template X>
int defaulted_template_argument()
{
    typename TT<int>::type v = 2;
    return v;
}
/* D6 */
template <class T> concept HasPlus = requires { T::twice(1); typename T::template X<int>; };
struct Twice { static int twice(int a) noexcept { return a * 2; } template <class> struct X {}; };
template <class T> int elsewhere(int a = T::twice(2)) noexcept(noexcept(T::twice(1)))
{
    struct Local { int m = T::twice(3); };
    auto l = [](decltype(T::twice(1)) b) { return T::twice(b); };
    return a + Local{}.m + l(4);
}
/* L1-L4 */
int bound(long) { return 1; }
template <class T> int nondependent() { return bound(0); }
int bound(int) { return 2; }
namespace N { struct S {}; int found_by_adl(S) { return 3; } }
int inherited_name() { return 4; }
template <class T> struct Shadow : T {
    int f() { return inherited_name(); }
    Shadow *self() { return this; }
};
struct HasName { int inherited_name() { return 100; } };
template <class T> int adl(T t) { return found_by_adl(t); }

/* D3: a using-declarator that is a pack expansion */
struct TakesInt {
    int operator()(int) { return 1; }
};
struct TakesChar {
    int operator()(char) { return 2; }
};
template <class... T> struct Overloads : T... {
    using T::operator()...;
};

int main()
{
    Overloads<TakesInt, TakesChar> overloads;
    if (overloads(1) + overloads('a') != 3)
        return 100;
    if (Qualified<Lib>(5).get() != 5 || TemplateId<Lib>(6).u != 6 ||
        Decltype<Lib>(7).get() != 7)
        return 1;
    Using<Lib> u(8);
    Using<Lib>::K k = Using<Lib>::k;
    if (u.get() != 8 || static_cast<long>(u) != 16 || -u != -8 || k != 4)
        return 2;
    Pack<G1, G2> p;
    if (p.get(0) != 3 || p.get() != 4 || ByDecltype<Lib>(9).get() != 9)
        return 3;
    if (Lib::Friend::peek() != 13 || Lib::peeker() != 14)
        return 4;
    if (dependent_template_argument<Names>() != 1 ||
        defaulted_template_argument<Names>() != 2)
        return 5;
    static_assert(HasPlus<Twice>);
    static_assert(!HasPlus<int>);
    if (elsewhere<Twice>() != 4 + 6 + 8 || !noexcept(elsewhere<Twice>()))
        return 6;
    if (nondependent<int>() != 1)
        return 7;
    if (adl(N::S{}) != 3)
        return 8;
    if (Shadow<HasName>().f() != 4)
        return 9;
    return 0;
}
