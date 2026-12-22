/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.default]/4: a friend declaration with a default argument is a
   definition */
void g(int);
class A {
    friend void f(int = 1);
    friend void ::g(int = 2);
    friend void h(int = 3) {}
};
