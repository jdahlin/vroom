/* [dcl.ambig.res]/1, [basic.scope.class]/1: in a declaration of a class
   template's member outside the class, R (*cb)(int) is a parameter whose type
   the class declares, and found(hid()), which argument-dependent lookup alone
   finds, a static data member's initializer */
struct hid { friend int found(hid) { return 6; } };
struct In { int v; };
template <class T> struct X {
    using R = int;
    int r = 0;
    static int a;
    X() = default;
    X(R (*f)());
    void on(R (*cb)(int));
    template <class U> U member(R (*cb)(int), U);
    struct Nested { using Q = int; int n = 0; void on(Q (*cb)(int)); };
    struct Arg { int v; };
    static int mk(Arg(a));
};
template <class T> void X<T>::on(R (*cb)(int)) { r = cb(4); }
template <class T> X<T>::X(R (*f)()) { r = f(); }
template <class T> template <class U> U X<T>::member(R (*cb)(int), U u) { return cb(1) + u; }
template <class T> void X<T>::Nested::on(Q (*cb)(int)) { n = cb(2); }
template <class T> int X<T>::mk(Arg(a)) { return a.v; }
template <class T> int X<T>::a(found(hid()));
struct P { using R = int; int r = 0; void on(R (*cb)(int)); static int s; };
void P::on(R (*cb)(int)) { r = cb(5); }
int P::s(found(hid()));
int twice(int i) { return 2 * i; }
int three() { return 3; }
int main() {
    X<int> x; x.on(twice);
    X<int> y(three);
    X<int>::Nested n; n.on(twice);
    P p; p.on(twice);
    if (x.r != 8 || y.r != 3 || n.n != 4 || p.r != 10) return 1;
    if (x.member(twice, 5) != 7 || X<int>::mk({9}) != 9) return 2;
    return X<int>::a == 6 && P::s == 6 ? 0 : 3;
}
