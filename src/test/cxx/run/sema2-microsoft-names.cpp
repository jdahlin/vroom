/* cxx-run-flags: -fsema2 -w -fms-extensions -fms-compatibility */
/* [impl.clang] -fms-extensions: __FUNCSIG__, __builtin_FUNCSIG() and, with
   -fms-compatibility, the qualified __FUNCTION__ */
#line 1 "names.cpp"
extern "C" int puts(const char*);
template <class T, class U = int> struct V { struct I {}; static void m() { puts(__FUNCTION__); puts(__FUNCSIG__);} };
struct S {}; union W {}; enum E {e}; enum class F {g};
namespace { struct U { void f() { puts(__FUNCTION__); puts(__FUNCSIG__); } }; void z() { puts(__FUNCTION__); puts(__FUNCSIG__);} }
inline namespace q { struct Q { static void f() { puts(__FUNCTION__); puts(__FUNCSIG__);} }; }
template <auto N> struct X { static void m() { puts(__FUNCTION__); puts(__FUNCSIG__);} };
template <template <class...> class TT> struct Y { static void m() { puts(__FUNCTION__); puts(__FUNCSIG__);} };
template <class... Ts> struct Z { static void m() { puts(__FUNCTION__); puts(__FUNCSIG__);} };
int g;
void classes() { V<S>::m(); V<V<S>>::m(); V<V<S>::I>::m(); V<W&>::m(); V<const E>::m(); V<F(S)>::m(); V<S S::*>::m(); V<U>::m(); V<Q>::m(); U().f(); z(); Q::f(); X<e>::m(); X<F::g>::m(); X<&g>::m(); X<3u>::m(); Y<V>::m(); Z<S,E>::m(); Z<>::m(); Z<Z<S*>>::m(); V<Z<S> const*>::m(); X<nullptr>::m(); 
 struct L {}; V<L>::m(); auto l = []{ return __FUNCTION__; }; V<decltype(l)>::m(); puts(__func__); }
namespace members {
#define P(x) puts(x)
struct S { S(int){ P(__FUNCSIG__); P(__FUNCTION__); } ~S() { P(__FUNCSIG__); P(__FUNCTION__);} int f(const char*, ...) const & { P(__FUNCSIG__); return 0; } static void s(S*, const S&, int[3]) { P(__FUNCSIG__); } operator int() { P(__FUNCSIG__); P(__FUNCTION__); return 1; } bool operator==(int) noexcept { P(__FUNCSIG__);P(__FUNCTION__); return 1;} virtual void v() volatile { P(__FUNCSIG__); } };
enum E { e }; enum class F { g }; namespace n { namespace { struct U {}; } inline namespace q { template <class T, int N> struct V { template <class W> void m(W, V*, E) { P(__FUNCSIG__); P(__FUNCTION__); P(__PRETTY_FUNCTION__); } }; } void h(U) { P(__FUNCSIG__); } }
template <class T, F f> void g(T, T*) { P(__FUNCSIG__); P(__FUNCTION__);P(__PRETTY_FUNCTION__); }
struct A { enum K { k } ; struct { void f() { P(__FUNCSIG__);P(__FUNCTION__); } } x; };
template<class T> void tt() { P(__FUNCSIG__); }
void fp(int (*)(S), int S::*, void (S::*)(E)) { P(__FUNCSIG__); }
void main_() { P(__FUNCSIG__); S s(1); s.f(""); S::s(&s, s, 0); (void)int(s); (void)(s==1); s.v(); n::V<S*, 3> v; v.m(e, &v, e); n::h({}); g<S, F::g>(s, &s); g<E, F::g>(e, 0); A a; a.x.f(); tt<n::V<int,3>>(); tt<int(*)(S)>(); tt<A::K>(); tt<S&>(); tt<const char[3]>(); fp(0,0,0); auto l = [](int x) { P(__FUNCSIG__); P(__FUNCTION__); }; l(1); struct L { void m() { P(__FUNCSIG__);P(__FUNCTION__); } } q; q.m(); [](auto x) { P(__FUNCSIG__); P(__FUNCTION__);}(s); }
}
namespace globals {
const char *a = __FUNCSIG__, *b = __FUNCTION__, *c = __builtin_FUNCSIG(), *d = __PRETTY_FUNCTION__;
template<class T> void f(){ decltype(__FUNCTION__) &r = __FUNCTION__; puts(r); constexpr auto x = __builtin_FUNCSIG(); puts(x);  static_assert(sizeof(__FUNCTION__)==11); static_assert(sizeof(__FUNCSIG__)==40);}
void main_(){ puts(a); puts(b); puts(c); puts(d); f<int>(); }
}
int main() { classes(); members::main_(); globals::main_(); }
