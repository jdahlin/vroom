/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [temp.deduct.call]/4: no array of a parameter is deduced from a function */
template <class T, int N> int f(T (&)[N]);
template <class T, int N> int h(const T (&)[N]);
template <class T> int k(T (&&)[]);
int g(int);
int x = f(g);
int y = h(g);
int z = k(g);
