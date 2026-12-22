/* diag-vxx-flags: -std=c++20 -fsema2 */
/* C++23's explicit object parameter is not C++20's ([dcl.fct]/3) */
struct A {
    void f(this A &);
    int g(this const A &, int) { return 0; }
    template <class T> void t(this T &&);
};
void n(this int);
