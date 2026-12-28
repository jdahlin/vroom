/* cxx-run-flags: -std=c++20  -w */
/* [basic.def.odr]/2, /10, [temp.inst]/3: which of a template's variables are
   initialized: those that are odr-used, in a function that nothing calls too;
   not those named in a discarded statement, an unevaluated operand, a default
   argument or default member initializer that nothing uses, or a template
   that is not instantiated.  The set is clang's */
int made[64];
int made_variable[64];
int bump(int k)
{
    made[k]++;
    return k;
}
int bump_variable(int k)
{
    made_variable[k]++;
    return k;
}
template <int I> struct A {
    static int v;
};
template <int I> int A<I>::v = bump(I);
template <int I> int var = bump_variable(I);

/* never initialized: the program links without the function */
int defined_nowhere();
template <int I> struct N {
    static int v;
};
template <int I> int N<I>::v = defined_nowhere();
template <int I> int absent = defined_nowhere();
template <class T> int links()
{
    if constexpr (sizeof(T) > 100)
        return N<1>::v + absent<1>;
    else
        return 0;
}
int not_defaulted(int k = N<2>::v + absent<2>)
{
    return k;
}
struct NotMade {
    int d = N<3>::v + absent<3>;
};

// 1 discarded, nondependent; 2 taken
template <class T> int f() { if constexpr (sizeof(T) > 100) return A<1>::v + var<1>; else return A<2>::v + var<2>; }
// 3 unused default; 4 used default
int never(int k = A<3>::v + var<3>) { return k; }
int once(int k = A<4>::v + var<4>) { return k; }
// 5 default member init never constructed; 6 ctor not using it; 7 ctor defined, unused
struct X5 { int d = A<5>::v + var<5>; };
struct X6 { int d = A<6>::v + var<6>; X6(int) : d(0) {} };
struct X7 { int d = A<7>::v + var<7>; X7(int) {} };
// 8 aggregate with, 9 aggregate without
struct X8 { int d = A<8>::v + var<8>; };
struct X9 { int d = A<9>::v + var<9>; };
// 10,11 template function default arg
template <class T> int g(T t, int k = A<10>::v + var<10>) { return k; }
template <class T> int h(T t, int k = A<11>::v + var<11>) { return k; }
// 12 class template default member init; 13 unused member; 14 used member; 15 used init
template <class T> struct C { int d = A<12>::v + var<12>; C(int) : d(1) {} int un() { return A<13>::v + var<13>; } int us() { return A<14>::v + var<14>; } };
template <class T> struct D { int d = A<15>::v + var<15>; };
// 16 generic lambda discarded, 17 taken, 18 lambda never called
// 19 constrained overload not chosen, 20 chosen
template <class T> requires (sizeof(T) > 100) int o(T) { return A<19>::v + var<19>; }
template <class T> int o(T) { return A<20>::v + var<20>; }
// 21 unused template, 22 unused nontemplate inline, 23 static
template <class T> int ut() { return A<21>::v + var<21>; }
inline int ui() { return A<22>::v + var<22>; }
static int us() { return A<23>::v + var<23>; }
// 24 dependent index via template, sizeof; 25 noexcept operand; 26 decltype
template <int I> int dep() { return A<I>::v + var<I>; }
int unev = sizeof(A<25>::v) + sizeof(var<25>) + noexcept(A<26>::v) + sizeof(decltype(A<27>::v)) ;
// 28 default arg of unused ctor in template class, 29 static_assert-ish requires
template <class T> struct E { E(int k = A<28>::v + var<28>) {} int m(int k = A<29>::v + var<29>) { return k; } int n(int k = A<30>::v + var<30>) { return k; } };
template <class T> concept Has = requires { A<31>::v + var<31>; };
// 32: sizeof first then dead code
int first = sizeof(A<32>::v) + sizeof(var<32>);
inline int later() { return A<32>::v + var<32>; }
// 33 address; 34 discarded in non-template; 35 defaulted ctor used; 36 noexcept(false) arg dependent
template <int *P> struct Ptr {};
Ptr<&A<33>::v> ptr;
int nt() { if constexpr (sizeof(int) > 100) return A<34>::v + var<34>; return 0; }
struct X35 { int d = A<35>::v + var<35>; X35() = default; };
struct X36 { int d = A<36>::v + var<36>; X36() = default; };
int main() {
  f<int>(); never(0); once(); X6 x6(1); if (false) X7 x7(1); X8 x8{}; X9 x9{1}; g(1); h(1, 2); C<int> c(1); c.us(); D<int> d; (void)d;
  auto l = [](auto a) { if constexpr (sizeof(a) > 100) return A<16>::v + var<16>; else return A<17>::v + var<17>; }; l(1);
  auto m = [](auto a) { return A<18>::v + var<18>; };  (void)m;
  o(1); dep<24>(); E<int> e; e.m(1); e.n(); (void)Has<int>; X35 x35; (void)x35;

    if (links<int>() || not_defaulted(0))
        return 100;
    const int used[] = {2, 4, 7, 8, 10, 14, 15, 17, 20, 22, 23, 24, 28, 30, 32, 33, 35};
    int expected[64] = {};
    for (int i : used)
        expected[i] = 1;
    for (int i = 0; i < 64; i++) {
        if (made[i] != expected[i])
            return i;
        /* (33 is a template argument, of the member alone) */
        if (made_variable[i] != (i != 33 && expected[i]))
            return 100 + i;
    }
    return 0;
}
