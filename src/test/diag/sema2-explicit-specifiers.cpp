/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.fct.spec]/3: explicit-specifiers, evaluated before the constructor is
   declared */
struct A { int n; template<int a> struct E { explicit(1 << a) E(int); }; };
template<int a> struct E { explicit(1 << a) E(int); };
E<-1> e(0);
template <typename T> struct F { explicit((T{}, false)) F(int); };
F<void ()> f = 1;
struct A3 { explicit(sizeof(int) - 3) A3(int); };
struct B3 { explicit(  1 << -1) B3(int); };
int n; struct C3 { explicit(n) C3(int); };
struct D3 { D3(int) noexcept(1 << -1); };
struct B2 { explicit(false) explicit B2(int); explicit explicit B2(long); };
