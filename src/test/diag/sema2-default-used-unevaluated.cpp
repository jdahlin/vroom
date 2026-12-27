/* diag-vxx-flags: -std=c++20  -fsyntax-only */
/* [impl.clang]: what a default member initializer or a default argument calls
   is instantiated where an unevaluated operand uses the default, too */
template <int N> int no() { static_assert(N < 0); return 0; }
struct S { int x = no<0>(); };
int aggregate = sizeof(S{});
int f(int = no<1>());
int argument = sizeof(f());
struct K { K(int = no<2>()); };
int constructor = sizeof(K{});
struct Unused { int x = no<3>(); };
int given = sizeof(Unused{1}) + sizeof(new Unused);
void unused(int = no<4>());
int passed = sizeof((unused(1), 1));
