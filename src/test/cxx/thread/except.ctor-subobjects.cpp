/* [except.ctor]/3: "If the compound-statement of the function-body of a constructor exits via an exception,
   the destructors for the fully constructed base classes and non-variant members are invoked in reverse order
   of their construction": a base, members, a copy constructor that throws part way, a return in the body, and
   a constructor that does not throw (nothing destroyed twice).  (Here, not in run/: it needs the host's
   unwinder.) */
extern "C" int printf(const char *, ...);

static int live;
static int order[8], steps;

struct Counted {
    int id;
    Counted(int i = 0) : id(i) { ++live; }
    Counted(const Counted &o) : id(o.id) { ++live; }
    ~Counted() { --live, order[steps++] = id; }
};

static void thrower() { throw 1; }

struct Base : Counted {
    Base() : Counted(1) {}
};

struct Derived : Base {
    Counted a, b;
    Derived() : a(2), b(3) { thrower(); }
};

struct Partial {
    Counted a;
    Counted b;
    Partial(bool fail) : a(4), b(5)
    {
        if (fail)
            return_early();
    }
    static void return_early() { thrower(); }
};

struct Returns {
    Counted a;
    Returns(bool early) : a(6)
    {
        if (early)
            return;
        thrower();
    }
};

struct CopyThrows {
    Counted a, b;
    CopyThrows() : a(7), b(8) {}
    CopyThrows(const CopyThrows &o) : a(o.a) { thrower(); }
};

int main()
{
    int bad = 0;
    try {
        Derived d;
    } catch (int) {
    }
    bad += live != 0;
    /* reverse order of construction: b, a, then the base */
    bad += steps != 3 || order[0] != 3 || order[1] != 2 || order[2] != 1;
    steps = 0;
    try {
        Partial p(true);
    } catch (int) {
    }
    bad += live != 0 || steps != 2 || order[0] != 5 || order[1] != 4;
    try {
        Returns r(true);
        bad += live != 1;
    } catch (int) {
        bad += 1;
    }
    bad += live != 0;
    try {
        Returns r(false);
    } catch (int) {
    }
    bad += live != 0;
    CopyThrows c;
    try {
        CopyThrows d(c);
    } catch (int) {
    }
    bad += live != 2;
    printf("%d\n", bad);
    return bad;
}
