//% flags -std=c++20 -Wno-unused-value
[[deprecated]] int f(); [[deprecated("use g")]] int f2(); __attribute__((deprecated("a", "g"))) int f3(); int f4() __attribute__((deprecated));
struct [[deprecated]] S { int a; void m(); }; struct [[deprecated("old")]] S2 {}; 
using A [[deprecated]] = int; typedef int A2 [[deprecated("x")]]; using B = S; 
enum [[deprecated]] E { e1, e2 [[deprecated]] }; enum E3 { q [[deprecated("qq")]] };
namespace [[deprecated]] N { int x; } namespace [[deprecated("nn")]] N2 { int y; namespace M { int z; } }
[[deprecated]] int v; [[deprecated]] extern int w;
template <class T> struct [[deprecated]] TS { T t; static int s; }; template <class T> [[deprecated]] T tf(T); template <class T> [[deprecated("tv")]] constexpr T tv = 0;
template <class T> struct U { [[deprecated]] void m(); using X [[deprecated]] = T; [[deprecated]] int d; [[deprecated]] U(int); U(); [[deprecated]] ~U(); [[deprecated]] static int st; };
struct O { [[deprecated]] O(); O(int); [[deprecated]] O(const O &); [[deprecated]] int operator+(int); [[deprecated]] operator int(); int m [[deprecated("mm")]]; [[deprecated]] int fn(); int k = m; void self() { m = 1; fn(); } };
int k1 = f(), k2 = f2(), k3 = f3(), k4 = f4();
S s; S2 s2; S *sp; A a; A2 a2; B b; E e = e1; int i2 = e2; int i3 = q;
int n1 = N::x; int n2 = N2::y; int n3 = N2::M::z; int vv = v; int ww = w;
TS<int> ts; int tt = tf(1); int tvv = tv<int>;
void z() { U<int> u; u.m(); U<int>::X x; u.d = 1; U<int> u2(1); U<int>::st = 1; }
void y() { O o; O o1(1); O o2 = o1; o1 + 1; (void)(int)o1; o1.m = 1; o1.fn(); auto p = &O::fn; auto p2 = &f; sizeof(f()); decltype(f()) d; }
[[deprecated]] void old() { f(); S s; } struct [[deprecated]] Old { S s; void g() { f(); } };
void S::m() { f(); a = 1; }
template <class T> void inst(T t) { f(); t.m(); typename T::X x; } template void inst(U<int>);
using namespace N; namespace NA = N;
S fr(S s) { return s; }
struct D : S { }; struct D2 : O { D2() {} };
namespace std { inline namespace __1 { template <class T> struct S {}; struct Q {int a;}; } }
template <class T> [[deprecated]] void g(T, int); void inline_namespace() { g(std::S<std::Q>(), 1); }
struct [[deprecated]] Out { Out &operator=(Out &&); Out *get(); }; Out &Out::operator=(Out &&) { return *this; } inline Out *Out::get() { return this; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
template <class T> using member_quiet = typename T::X;
#pragma clang diagnostic pop
template <class T> using member_warned = typename T::X;
template <template <class> class O, class T> struct Detect { using type = O<T>; };
using D1 = Detect<member_quiet, U<int>>::type; using D2_ = Detect<member_warned, U<char>>::type;
