/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.spec]/3: where explicit may not be written, and copy-list-
   initialization that chooses an explicit constructor */
struct B {
    B(int, int);
    explicit B(int);
};
B x = {1};
explicit void f();
struct C {
    explicit void g();
};
