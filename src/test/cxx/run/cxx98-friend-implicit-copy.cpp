/* cxx-run-flags: -std=c++98 */
/* A friend naming an implicit copy constructor that is not trivial. */
struct M {
    int v;
    M() : v(0) {}
    M(const M &o) : v(o.v) {}
};
struct B {
    M m;
};
struct X {
    friend B::B(const B &);
};
int main()
{
    B a;
    B b(a);
    return b.m.v;
}
