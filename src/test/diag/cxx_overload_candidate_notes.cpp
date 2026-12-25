/* [over.match.viable]: no candidate takes the call, and each says why */
/* diag-differs: vcc words it by the rule */
struct A {};
struct B {
    void f(int);
    void f(int, int);
    void call() { A a; f(a); }
};
