/* [abi:vtable-ctor], [abi:vtable-components]: a nearly empty virtual base
   that is the primary base of two bases is at the address of the first
   only.  In the second's constructor a pointer to the virtual base is its
   real address (its offset read past the vcall offsets), and calls through
   it reach the class's own overriders, by the base's own virtual table
   pointer that the VTT gives */
extern "C" int printf(const char *, ...) throw();
struct V { virtual void v() { printf("V::v\n"); } virtual void w() { printf("V::w\n"); } };
struct A { long a; A() : a(1) {} };
struct D : virtual V { long d; D() : d(2) { v(); w(); } };
struct E : virtual V {
    long e;
    E() : e(3) { show("ctor"); }
    void show(const char *s) {
        V *p = this;
        printf("%s %ld\n", s, e);
        v(); w(); p->v(); p->w();
        printf("%d\n", same(p));
    }
    virtual void x() {}
    bool same(V *q) { V *p = this; return p == q; }
    void w() { printf("E::w %ld\n", e); }
};
struct F : D, E { void w() { printf("F::w\n"); } };
struct E2 : E {};
struct H : D, E2 {};
/* the primary virtual base V is not the only V of K */
struct W : V { int x; W() : x(4) {} };
struct K : virtual V, virtual W {};
int main() {
    { F f; V *a = static_cast<D *>(&f); E *e = &f; printf("%d %d\n", e->same(a), static_cast<V *>(e) == a); }
    { H h; V *a = static_cast<D *>(&h); printf("%d\n", h.same(a)); }
    E e;
    K k;
    W *w = &k;
    w->v();
    printf("%d\n", w->x);
    return 0;
}
