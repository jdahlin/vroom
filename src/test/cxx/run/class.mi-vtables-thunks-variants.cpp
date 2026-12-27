/* [class.virtual], [class.mi], [abi:vtable]: overriders found through
   secondary and virtual bases, by thunks that move `this` and the result;
   constructors and destructors that see their own class's functions. */
extern "C" int printf(const char *, ...);

struct A { int a = 1; virtual int f() { return a; } virtual A *self() { return this; } virtual ~A() { printf("~A %d\n", f()); } };
struct B { int b = 2; virtual int g(int x) { return b + x; } virtual B *me() { return this; } virtual ~B() { printf("~B %d\n", g(0)); } };
struct C : A, B {
    int c = 3;
    int f() override { return a * 100 + c; }
    int g(int x) override { return a * 1000 + b * 100 + c * 10 + x; }
    C *self() override { return this; }
    C *me() override { return this; }
    ~C() override { printf("~C %d %d\n", f(), g(1)); }
};
struct V { int v = 5; virtual int h() { return v; } virtual V *up() { return this; } virtual ~V() { printf("~V %d\n", h()); } int plain() { return v * 2; } };
struct L : virtual V { int l = 6; int h() override { return l * 10 + v; } L *own() { return this; } L() { printf("L %d\n", h()); } ~L() { printf("~L %d\n", h()); } };
struct R : virtual V { int r = 7; virtual int k() { return r; } R() { printf("R %d\n", h()); } ~R() { printf("~R %d %d\n", h(), k()); } };
struct D : L, R { int d = 8; int h() override { return d * 100 + l * 10 + v; } D *mine() { return this; } int k() override { return d; } D() { printf("D %d\n", h()); } ~D() { printf("~D %d %d\n", h(), k()); } };
struct E : D, C { int e = 9; int g(int x) override { return e + x; } int h() override { return e * 1000; } };
struct Pure { virtual int p() = 0; virtual ~Pure() = default; int q() { return p() + 1; } };
struct Impl : virtual Pure, A { int p() override { return 40 + a; } };
struct Deep : Impl, L { int p() override { return 50 + l; } };
struct Plain { int x = 11; };
struct HasPlain : virtual Plain { int y = 12; };
struct Two : virtual Plain, HasPlain { int z = 13; Two() : Plain() { x = 20; } };

__attribute__((noinline)) int cb(B *b) { return b->g(3) + b->me()->b; }
__attribute__((noinline)) int cv(V *v) { V *u = v->up(); return u->h() + (u == v) + u->plain(); }
__attribute__((noinline)) int cr(R &r) { return r.h() + r.k() + r.v; }
__attribute__((noinline)) int cp(Pure &p) { return p.p() + p.q(); }
__attribute__((noinline)) int cplain(Plain *p) { return p ? p->x : -1; }

int main()
{
    {
        C c;
        printf("%d %d\n", cb(&c), c.self()->c);
        A *a = &c;
        printf("%d %d\n", a->f(), a->self()->a);
    }
    {
        D d;
        printf("%d %d %d\n", cv(&d), cr(d), d.mine()->d);
        L *l = &d;
        printf("%d %d\n", cv(l), l->own()->l);
    }
    {
        E e;
        printf("%d %d %d %d\n", cv(&e), cr(e), cb(&e), int(sizeof(E) < sizeof(D) + sizeof(C) + 2 * sizeof(void *)));
    }
    {
        Impl i;
        Deep d;
        printf("%d %d %d\n", cp(i), cp(d), cv(&d));
    }
    {
        Two t;
        HasPlain *h = &t;
        HasPlain *none2 = 0;
        printf("%d %d %d\n", cplain(&t), cplain(h), cplain(none2));
        HasPlain copyable;
        printf("%d %d\n", copyable.x, int(sizeof(Two) < 2 * sizeof(HasPlain)));
    }
    return 0;
}
