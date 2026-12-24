/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only -Wno-error=c++11-narrowing */
/* [dcl.init.list]/3: narrowing is an error of -Wc++11-narrowing, demoted
   here; a substitution fails for it all the same */
template <class T> T &&declval();
template <class T, class U>
concept ListInitializable = requires { T{declval<U>()}; };
static_assert(!ListInitializable<int, double>);
double d = 3;
float f{d};
int i{1.5};
