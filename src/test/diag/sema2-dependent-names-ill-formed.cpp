/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.res], [temp.names], [temp.arg.template], [temp.local]: dependent
   names that clang rejects too */
struct S {
    static const int v = 1;
    using T = int;
    struct C {};
    int m;
    static int f() { return 2; }
};
template <class T> void no_typename() { S::T x = 0; typename S::T y = x; }
template <class T> int not_a_member() { return T::nothing; }
int a = not_a_member<S>();
template <class T> void not_a_template(T t) { t.template m<int>(); }
void b() { not_a_template(S{}); }
template <template <class> class TT> struct Takes {};
template <class T> struct NoTemplate { Takes<T::template C> t; };
NoTemplate<S> c;
template <class T> struct UsingNothing : T { using T::nothing; };
UsingNothing<S> d;
template <class T> struct UsingTypename : T { using typename T::m; };
UsingTypename<S> e;
namespace N {}
template <class T> int in_namespace() { return N::nothing; }
template <class T> struct Shadow {
    template <class T> void f();
};
void twice() { auto l = []<class U, class U>() {}; }
/* [temp.names], [temp.res]: a template before :: without arguments, a
   dependent specifier where a class is needed */
struct Holds {
    template <class U> struct X { static int v(); };
};
int f = Holds::X::v();
template <class T> void T::g() {}
template <class T> int T::y = 1;
/* [enum.udecl]/1 */
template <class T> void used() { using enum T::E; }
/* [temp.dep.candidate]: declared after the template's definition, seen by
   argument-dependent lookup alone */
template <class T> int late(T t) { return l2(t); }
namespace Late { struct Arg {}; }
int l2(Late::Arg);
int r = late(Late::Arg());
/* [class.base.init]: a dependent mem-initializer that names no class */
struct Bases { using Q = int; using Base = S::C; };
template <class T> struct Init : T::Base { Init() : T::Base(), T::Q(2) {} };
Init<Bases> init;
/* [temp.res]/5: a statement's type without typename, in a cast's operand
   too */
template <class T> int untyped() { T::T y; return 0; }
template <class T> int untyped_lambda() {
    return static_cast<int>([] { T::T x; return 0; }());
}
/* [temp.deduct]/8, [class.access]: outside deduction, the member */
class Hidden { using type = int; };
template <class T> struct Uses { typename T::type x; };
Uses<Hidden> uses;
/* [expr.prim.id.qual]: an alias template's type with no members */
template <class T> using Same = T;
int no_members = Same<int>::y;
