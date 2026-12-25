/* diag-vxx-flags: -std=c++20 -fsema2 -w */
/* sema2: -w leaves out a warning's notes too; an error after it has its
   own */
struct Pair {
    int a, b;
};
Pair twice() { return Pair{.a = 1, .a = 2}; }
class C {
    int hidden;
};
int reads(C c) { return c.hidden; }
