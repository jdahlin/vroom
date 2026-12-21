/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.friend]: friend declarations ill-formed, a hidden friend that
   ordinary lookup does not find ([namespace.memdef]/3), a private member
   used by a function that is no friend */

struct A {
    friend int data;
    friend virtual void v();
    friend static void s();
    friend int;
};
struct B {
    friend void f();
    friend int f();
};
struct Hidden {
    friend void only_by_adl(Hidden);
    friend void nothing();
};
void use()
{
    nothing();
}
class Locked {
    int key = 1;
    friend struct Opener;
    friend int open_it(const Locked &l) { return l.key; }
};
struct Opener {
    static int get(const Locked &l) { return l.key; }
};
int stranger(const Locked &l) { return l.key; }
