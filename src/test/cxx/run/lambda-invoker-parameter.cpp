/* A captureless lambda's conversion to function pointer: a class parameter
   passed by address reaches the call operator as the object its caller
   built, no copy or move, destroyed once (clang's).  vcc moved it once
   more. */
extern "C" int printf(const char *, ...);

static int moves, copies, destroyed;

struct P {
    int v;
    P(int v) : v(v)
    {
    }
    P(P &&o) : v(o.v)
    {
        moves++;
    }
    P(const P &o) : v(o.v)
    {
        copies++;
    }
    ~P()
    {
        destroyed++;
    }
};

struct M {
    int v;
    M(M &&o) = default;
    M(int v) : v(v)
    {
    }
};

static constexpr int constant()
{
    struct C {
        int v;
        constexpr C(int v) : v(v)
        {
        }
        constexpr C(C &&o) : v(o.v)
        {
        }
    };
    int (*f)(C) = [](C c) { return c.v; };
    return f(C(6));
}

static void generic()
{
    auto g = [](auto p, int k) { return p.v + k; };
    int (*h)(P, int) = g;
    int r = h(P(5), 1);
    printf("%d %d %d\n", r, moves, copies);
}

int main()
{
    generic();
    {
        int (*f)(P) = [](P p) { return p.v; };
        int r = f(P(3));
        printf("%d %d %d\n", r, moves, copies);
        P q(4);
        r = f(static_cast<P &&>(q));
        printf("%d %d %d\n", r, moves, copies);
        int (*m)(M, M) = [](M a, M b) { return a.v * 10 + b.v; };
        printf("%d %d\n", m(M(1), M(2)), constant());
    }
    printf("%d\n", destroyed);
    return 0;
}
