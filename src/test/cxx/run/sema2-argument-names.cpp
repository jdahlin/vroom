/* cxx-run-flags: -fsema2 -w */
/* [impl.clang] __PRETTY_FUNCTION__: template arguments as clang prints them:
   characters, enumerators, an argument's type where the parameter has a
   placeholder type or the template is a function's, a pack's ellipsis after its
   whole type; [ext:clang_unnamed_parenthesized_pack] */
extern "C" int puts(const char *);
#define P puts(__PRETTY_FUNCTION__)
namespace values {
enum E { e }; enum class F : char { f = 3 };
template <auto V> void a() { P; } template <auto... V> void b() { P; } template <class T, T... V> void c() { P; } template <char C, short S, unsigned char U, bool B, wchar_t W> void d() { P; }
template <char... V> void g() { P; } template <class... T> void h(T &&...) { P; } template <class... T> void i(T (&...)[3]) { P; } template <class... T> void j(T (*...)(int)) { P; } template <class... T> void k(T *...) { P; } template <class C, class... T> void l(T C::*...) { P; }
struct S { int m; };
int fn(int) { return 0; }
void run() { a<'c'>(); a<(short)2>(); a<(signed char)1>(); a<1u>(); a<2ll>(); a<e>(); a<F::f>(); a<true>(); a<u'x'>(); b<'\x01', (short)2, '\n', '\'', (unsigned char)200, char(-1), u8'a', U'b', L'c'>(); c<char, 1, 2>(); c<short, 1>(); c<long, 4>(); d<1, 2, 3, true, 5>(); g<1, 'a'>(); int x; int y[3]; h(x, 2); i(y); j(fn); k(&x); l(&S::m); }
} // namespace values
namespace classes {
template <short S> struct X { void f() { P; } }; template <short... S> struct Y { void f() { P; } }; template <auto S> struct Z { void f() { P; } };
template <class T> void g() { P; } template <char C, char... D> struct U { void f() { P; } };
template <long L, unsigned... I> struct V { void f() { P; } };
enum class F : char { f = 3 }; template <F> struct I { void f() { P; } }; template <F, auto> void ff() { P; }
template <auto... A> struct AA { void f() { P; } }; template <class T, T... V> struct TT { void f() { P; } }; template <int> auto vv = [] { return __PRETTY_FUNCTION__; }();
template <unsigned U> constexpr const char *vf = __PRETTY_FUNCTION__; template <int N, long L> struct Mem { template <char C, unsigned U> static void f() { P; } };
void run() { X<2>().f(); Y<2, 3>().f(); Z<short(2)>().f(); g<X<2>>(); g<Y<2, 3>>(); g<Z<short(2)>>(); U<1, 2, 'a'>().f(); g<U<1, 'b'>>(); g<V<1, 2, 3>>(); V<1,2>().f(); g<Z<1u>>(); g<Z<'a'>>(); I<F{9}>().f(); I<F::f>().f(); ff<F{9}, F{8}>(); ff<F::f, F::f>(); g<Z<F{9}>>(); AA<1u, 'c', short(3), F{4}>().f(); g<AA<1l, L'\u1234'>>(); TT<unsigned, 1, 2>().f(); g<TT<char, 1, '\t'>>(); TT<char, 1, '\t'>().f(); Mem<1, 2>::f<'\\', 4>(); Z<char32_t(0x12345)>().f(); g<Z<__int128(3)>>(); }
} // namespace classes
namespace packs {
template <class... T> void a(T... x) { P; } template <class... T> void b(T *...x) { P; } template <class... T> void c(T (&...x)[2]) { P; } template <class... T> void d(T (*...x)(int, ...)) { P; }
template <class... T> void e(int i, const T &...x) { P; } template <class... T> void f(T... x, ...) { P; } template <class... T> void g(void (*p)(T...)) { P; } template <class C, class... T> void h(T C::*...x) { P; }
template <class C, class... T> void k(T (C::*...x)(int)) { P; } template <class... T> void l(void (*)(T...)) { P; } template <class T, unsigned... N> void m(const T (&...x)[N], int j) { P; }
int fd(int, ...) { return 0; }
struct S { int m; int f(int) { return 0; } }; int ff(int, ...) { return 0; } void gg(int) {}
void run() { int x[2]; a(1, 2); b(x); c(x, x); d(ff); e(1, 2); f(1); g(gg); h(&S::m); k(&S::f); l(gg); m<int, 2>(x, 3); int *y[2]; }
} // namespace packs
int main() { values::run(); classes::run(); packs::run(); }
