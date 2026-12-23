/* diag-vxx-flags: -std=c++20 -fsema2 -ftemplate-depth=2 */
/* sema2: [temp.inst]/16: a signature that calls its own template through a
   template argument nests until -ftemplate-depth ends it */
template <int N> struct S {};
template <typename T> S<T() + T()> operator+(T, T);
S<0> s;
int k = s + s;
