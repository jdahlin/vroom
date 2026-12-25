/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.lookup.argdep]/1: no argument-dependent lookup where unqualified
   lookup finds a member of a class */
struct P {};
int Fix(P *) { return 1; }
int Make(P) { return 3; }
struct B {
    static int Fix(P *) { return 2; }
    template <class T> static int Make(T) { return 4; }
    int run() { P p; return Fix(&p) * 100 + Make(p) * 10 + (Fix)(&p); }
    int later();
};
int B::later() { P p; return Fix(&p); }
int main() { B b; return b.run() != 242 || b.later() != 2; }
