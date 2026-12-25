/* diag-vxx-flags: -std=c++20 -fsema2 -ftemplate-depth=7 */
/* sema2: [temp.inst]/16: as clang, -ftemplate-depth=N allows the nesting one
   past N: eight default arguments and eight classes under 7 are accepted */
template <int N> struct F { static int f(int n = F<N - 1>::f()) { return n; } };
template <> struct F<0> { static int f() { return 0; } };
int k = F<8>::f();
template <int N> struct C { C<N - 1> below; };
template <> struct C<0> {};
C<8> c;
