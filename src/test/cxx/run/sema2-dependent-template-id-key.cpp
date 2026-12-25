/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: f<int>(x) with x dependent is a written template-id, recorded
   apart from the specialization f<int> it names once instantiated; both
   orders (the call in a template before and after f<int> is made) find
   the function (review on #1514).  Exit 6, as clang */
template <class T> int f(T x) { return x; }
template <class U> int g(U x) { return f<int>(x); }
int a() { return f<int>(1); }
template <class U> int h(U x) { return f<int>(x) + a() - 1; }
int main() { return g(3) + h(3); }
