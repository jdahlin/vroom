/* [class.copy.ctor]/1, /2: a constructor X(const X&, ...) or X(X&&, ...)
   whose other parameters have default arguments is a copy or move
   constructor, the one implicit members and by-value uses call (cppgc's
   BasicPersistent) */
extern "C" int printf(const char *, ...);

static int made = 0;

struct P {
    int v;
    int tag;
    explicit P(int v) : v(v), tag(0) {}
    P(const P &o, int t = ++made) : v(o.v), tag(t) {}
    P(P &&o, int t = 100) : v(o.v), tag(t) { o.v = -1; }
};

struct Holder {
    P p;
    P two[2];
};

struct Derived : P {
    Derived() : P(5) {}
};

static P pass(P p) { return p; }

int main()
{
    P a(3);
    P b = a;
    P c(static_cast<P &&>(b));
    printf("%d %d %d %d %d\n", b.v, b.tag, c.v, c.tag, a.tag);
    P d = pass(a);
    printf("%d %d %d\n", d.v, d.tag, made);
    Holder h{P(7), {P(8), P(9)}};
    Holder i = h;
    printf("%d %d %d %d %d\n", i.p.v, i.p.tag, i.two[0].v, i.two[1].v,
           i.two[1].tag);
    Holder j = static_cast<Holder &&>(i);
    printf("%d %d %d\n", j.p.tag, j.two[1].tag, i.p.v);
    Derived e;
    Derived f = e;
    printf("%d %d %d\n", f.v, f.tag, made);
    printf("%d %d\n", (int)__is_trivially_copyable(P),
           (int)__is_constructible(P, const P &));
    return 0;
}
