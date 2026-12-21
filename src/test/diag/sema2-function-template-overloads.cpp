/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: function templates: two equivalent definitions ([basic.def.odr]/1)
   and a call no partial ordering decides ([over.match.best]/3), clang's
   words and notes */
template <class T> int f(T) { return 1; }
template <class U> int f(U) { return 2; }
template <class T> int g(T, int) { return 1; }
template <class T> int g(int, T) { return 2; }
int x = g(1, 1);
