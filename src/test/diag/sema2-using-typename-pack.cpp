/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [namespace.udecl]/20, [temp.variadic]/5 a pack of typename
   using-declarators: one type, not two, not none */
template <class... Ts> struct S2 : Ts... { using typename Ts::x...; x mem() { return x(1); } };
struct F1 { typedef int x; }; struct F2 { typedef int x; }; struct F3 { typedef long x; };
S2<F1> a; S2<F1, F2> b; int i = a.mem() + b.mem();
S2<F1, F3> c;
S2<> d;
