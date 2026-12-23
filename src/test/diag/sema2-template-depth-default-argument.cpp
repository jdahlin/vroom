/* diag-vxx-flags: -std=c++20 -fsema2 -ftemplate-depth=4 */
/* sema2: [temp.inst]/16: a default argument whose call uses it again nests
   until -ftemplate-depth ends it (clang: "recursive evaluation of default
   argument") */
template <typename T> int f(T t, int = f(T()));
struct X {};
int q = f(X());
