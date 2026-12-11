/* cxx-run-flags: -std=c++98 */
/* [dcl.init]/17.6.3, [over.match.copy]/1.2: a copy-initialization from
   another class through operator D&(), D derived from the target C: the
   lvalue's C subobject is copied by C(C&) (CWG 5) */
int copies;
struct C {
    int v;
    C(int x) : v(x) {}
    C(C &o) : v(o.v + 1) { copies++; }
};
struct D : C {
    D() : C(40) {}
};
D d;
struct E {
    operator D &() { return d; }
} e;
int main()
{
    const C c = e;
    return !(c.v == 41 && copies == 1);
}
