/* [ext:gnu_statement_expressions]: a result of class type is copied from a
   glvalue last expression, into the result object itself, before the
   block's locals are destroyed */
extern "C" int printf(const char *, ...);

struct C {
    int v;
    const C *self;
    C(int n) : v(n), self(this) { printf("ctor %d\n", v); }
    C(const C &o) : v(o.v + 10), self(this) { printf("copy %d\n", v); }
    C(C &&o) : v(o.v + 100), self(this) { printf("move %d\n", v); }
    ~C() { printf("dtor %d %d\n", v, self == this); }
};

struct Holder {
    C c;
};

struct Plain {
    int a, b;
};

static void take(C c) { printf("take %d %d\n", c.v, c.self == &c); }

static C give(C &g) { return ({ g; }); }

int main()
{
    C g(5);
    {
        C r = ({
            C q(1);
            q;
        });
        printf("r %d %d\n", r.v, r.self == &r);
    }
    {
        C r = ({ g; });
        printf("r %d %d\n", r.v, r.self == &r);
    }
    {
        C r = ({ static_cast<C &&>(g); });
        printf("r %d\n", r.v);
    }
    {
        C r = ({
            C q(2);
            (q);
        });
        printf("r %d %d\n", r.v, r.self == &r);
    }
    {
        int n = ({ g; }).v;
        printf("n %d\n", n);
    }
    ({ g; });
    printf("discarded\n");
    {
        C r = ({ C(3); });
        printf("r %d %d\n", r.v, r.self == &r);
    }
    take(({ g; }));
    {
        C r = give(g);
        printf("r %d %d\n", r.v, r.self == &r);
    }
    {
        Holder h = {({ g; })};
        printf("h %d %d\n", h.c.v, h.c.self == &h.c);
    }
    Plain p = {1, 2};
    Plain q = ({
        Plain t = p;
        t.b = 7;
        t;
    });
    printf("p %d %d\n", q.a, q.b);
    return 0;
}
