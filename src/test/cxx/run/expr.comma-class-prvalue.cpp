/* [expr.comma]/1: a comma with a class prvalue right operand initializes the
   object with it: one object, constructed in place and destroyed once */
extern "C" int printf(const char *, ...);

static int made = 0, destroyed = 0, steps = 0;

struct T {
    int n;
    T(int n) : n(n) { made++; }
    ~T() { destroyed++; }
};

struct S {
    S *self;
    S() : self(this) {}
    S(const S &) : self(this) {}
    ~S() {}
};

struct P {
    T a, b;
};

static void step() { steps++; }
static void take(T a, T b) { printf("take %d %d\n", a.n, b.n); }
static T give() { return (step(), T(5)); }
static S give_s() { return (step(), S()); }
static bool at_home(S s) { return s.self == &s; }

static void report(const char *what)
{
    printf("%s %d %d %d\n", what, made, destroyed, steps);
}

int main()
{
    {
        T t = (step(), T(1));
        report("variable");
    }
    report("end");
    {
        P p{T(2), (step(), T(3))};
    }
    report("aggregate");
    take((step(), T(4)), (step(), (step(), T(6))));
    report("arguments");
    give();
    report("return");
    {
        T t = give();
        const T &r = (step(), T(7));
        printf("%d %d\n", t.n, r.n);
    }
    report("reference");
    S s = (step(), S());
    S g = give_s();
    printf("%d %d %d\n", s.self == &s, g.self == &g, at_home((step(), S())));
}
