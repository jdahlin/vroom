/* [abi:expressions]: a signature's expressions as they are written: the
   braced-init-list of an aggregate, a constructor (its default arguments
   behind it, [impl.clang]) and a new-expression, T({...}), imaginary
   literals, calls of literal operators and of static member functions, a
   vector_size of the parameter's type, a parameter of a function type */
namespace std
{
template <class E> class initializer_list
{
    const E *begin_;
    decltype(sizeof 0) size_;
};
} // namespace std
struct P { int x, y; }; struct Q { P p; int z[2]; }; struct K { K(int, int = 3); }; union U { int i; P p; };
template <class T> decltype(Q{1, 2, 3, 4}, T()) a(T) { return {}; }
template <class T> decltype(Q{{1, 2}, {3}}, T()) b(T) { return {}; }
template <class T> decltype(Q{P{1, 2}, 3}, T()) c(T) { return {}; }
template <class T> decltype(U{1}, U{}, T()) d(T) { return {}; }
template <class T> decltype(new P{1, 2}, T()) e(T) { return {}; }
template <class T> decltype(new int{7}, T()) f(T) { return {}; }
template <class T> decltype(new K{1}, T()) g(T) { return {}; }
template <class T> decltype(P{.x = 1, .y = 2}, T()) h(T) { return {}; }
template <class T> decltype(2.5i, 7i, T()) j(T) { return {}; }
template <class T, int N> using V = T __attribute__((vector_size(N * sizeof(T))));
template <class T> T v(V<T, 4> x) { return x[0]; }
template <class T> T w(T __attribute__((vector_size(16))) x) { return x[0]; }
struct S { template <class T> static T s1(T); static int s2(int); static int s2(long);
  template <class T> static auto k(T t) -> decltype(s2(t)) { return 0; }
  template <class T> static auto l(T t) -> decltype(s1(t)) { return t; }
  template <class T> static auto m(T t) -> decltype(S::s2(t)) { return 0; } };
int operator""_n(unsigned long long); long operator""_n(long double);
template <class T> auto n(T t) -> decltype(12_n + t) { return t; }
template <class T> auto o(T t) -> decltype(1.5_n + t) { return t; }
template <class A> struct Out { template <class T> static decltype(Q{sizeof(A), 2}, T()) in(T) { return {}; } };
typedef int v4 __attribute__((vector_size(16)));
void use(v4 q) { a(1); b(1); c(1); d(1); e(1); f(1); g(1); h(1); j(1); v<int>(q); w<int>(q); S::k(1); S::l(1); S::m(1); n(1); o(1); }
namespace lists {
struct A { int x[3]; }; struct B { B(int, int, int = 5); }; struct C { C(B, int = 9); }; struct E { E(std::initializer_list<int>, int = 4); };
struct P { int x, y; }; struct T2 { P p; T2(P); };
template <class T> decltype(C{{1, 2}}, T()) a(T) { return {}; }
template <class T> decltype(E{1}, T()) c(T) { return {}; }
template <class T> decltype(E{{1, 2}}, T()) d(T) { return {}; }
template <class T> decltype(T2{P{1, 2}}, T()) f(T) { return {}; }
template <class T> decltype(T2{{1, 2}}, T()) g(T) { return {}; }
template <class T> decltype(new A{{1, 2}}, T()) i(T) { return {}; }
template <class T> decltype(A{{sizeof(T)}}, T()) j(T) { return {}; }
template <class T> void k(int (*)(T x, decltype(x) y), T) {}
template <class T> void l(T x, auto (*p)(T y, int z) -> decltype(y + z + x)) {}
template <class T> void m(void (*p)(void (*q)(T u)), T) {}
void use() { a(1); c(1); d(1); f(1); g(1); i(1); j(1); k<int>(nullptr, 1); m<int>(nullptr, 1); l<int>(1, nullptr); }
}
namespace pointers {
template <class T, int (*compare)(T, T)> struct A {};
struct B {
    template <class T> static int by_template(T, T);
    static int plain(char, char);
    template <class T> static void f(A<T, by_template> &) {}
    template <class T> static void g(A<T, B::by_template> &) {}
    template <class T> static void f(A<T, plain> &) {}
    template <class T> static void g(A<T, B::plain> &) {}
};
void use()
{
    A<char, B::by_template> a;
    B::f(a);
    B::g(a);
    A<char, B::plain> b;
    B::f(b);
    B::g(b);
}
}
// MANGLE: _Z1aIiEDTcmtl1QLi1ELi2ELi3ELi4EEcvT__EES1_
// MANGLE: _Z1bIiEDTcmtl1QilLi1ELi2EEilLi3EEEcvT__EES1_
// MANGLE: _Z1cIiEDTcmtl1Qtl1PLi1ELi2EELi3EEcvT__EES2_
// MANGLE: _Z1dIiEDTcmcmtl1ULi1EEtlS0_EcvT__EES1_
// MANGLE: _Z1eIiEDTcmnw_1PilLi1ELi2EEcvT__EES1_
// MANGLE: _Z1fIiEDTcmnw_iilLi7EEcvT__EES0_
// MANGLE: _Z1gIiEDTcmnw_1KilLi1ELi3EEcvT__EES1_
// MANGLE: _Z1hIiEDTcmtl1Pdi1xLi1Edi1yLi2EEcvT__EES1_
// MANGLE: _Z1jIiEDTcmcmLCd0000000000000000_4004000000000000ELCi0_7EcvT__EES2_
// MANGLE: _Z1nIiEDTplclL_Zli2_nyELy12EEfp_ET_
// MANGLE: _Z1oIiEDTplclL_Zli2_neELe3fffc000000000000000EEfp_ET_
// MANGLE: _Z1vIiET_DvmlLi4EstS0__S0_
// MANGLE: _Z1wIiET_DvLi16E_S0_
// MANGLE: _Z3useDv4_i
// MANGLE: _ZN1S1kIiEEDTcl2s2fp_EET_
// MANGLE: _ZN1S1lIiEEDTcl2s1fp_EET_
// MANGLE: _ZN1S1mIiEEDTclsr1SE2s2fp_EET_
// MANGLE: _ZN5lists1aIiEEDTcmtlNS_1CEilLi1ELi2ELi5EELi9EEcvT__EES2_
// MANGLE: _ZN5lists1cIiEEDTcmtlNS_1EELi1EEcvT__EES2_
// MANGLE: _ZN5lists1dIiEEDTcmtlNS_1EEilLi1ELi2EELi4EEcvT__EES2_
// MANGLE: _ZN5lists1fIiEEDTcmtlNS_2T2EtlNS_1PELi1ELi2EEEcvT__EES3_
// MANGLE: _ZN5lists1gIiEEDTcmtlNS_2T2EilLi1ELi2EEEcvT__EES2_
// MANGLE: _ZN5lists1iIiEEDTcmnw_NS_1AEililLi1ELi2EEEcvT__EES2_
// MANGLE: _ZN5lists1jIiEEDTcmtlNS_1AEilstT_EEcvS2__EES2_
// MANGLE: _ZN5lists1kIiEEvPFiT_DtfL0p_EES1_
// MANGLE: _ZN5lists1lIiEEvT_PFDTplplfp_fp0_fL0p_ES1_iE
// MANGLE: _ZN5lists1mIiEEvPFvPFvT_EES1_
// MANGLE: _ZN5lists3useEv
// MANGLE: _ZN8pointers1B1fIcEEvRNS_1AIT_L_ZNS0_5plainEccEEE
// MANGLE: _ZN8pointers1B1fIcEEvRNS_1AIT_X11by_templateEEE
// MANGLE: _ZN8pointers1B1gIcEEvRNS_1AIT_L_ZNS0_5plainEccEEE
// MANGLE: _ZN8pointers1B1gIcEEvRNS_1AIT_Xsr1BE11by_templateEEE
// MANGLE: _ZN8pointers3useEv
