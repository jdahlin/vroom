/* diag-vxx-flags: -std=c++20 -fsema2 -ftemplate-depth=3 */
/* sema2: [temp.inst]/16: a signature that calls its own template through
   decltype nests until -ftemplate-depth ends it */
template <typename T> auto f(T t) -> decltype(f(t));
struct S {};
int k = f(S{});
