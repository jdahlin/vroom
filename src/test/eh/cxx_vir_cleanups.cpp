// The direct C++ to VIR builder's cleanups ([except.ctor], [class.temporary]):
// each step of a function throws in turn, and the order of construction and
// destruction is printed, which is clang++'s.
// EXPECTED is clang++'s hash of that order.
// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _ZL9argumentsv
// eh-prebuilt: _ZL8by_valuev
// eh-prebuilt: _ZL11trivial_abiv
// eh-prebuilt: _ZL11conditionalv
// eh-prebuilt: _ZL5loopsv
// eh-prebuilt: _ZL8extendedv
// eh-prebuilt: _ZL6arraysv
// eh-prebuilt: _ZL10aggregatesv
// eh-prebuilt: _ZL9allocatedv
// eh-prebuilt: _ZL7membersv
// eh-prebuilt: _ZL6copiesv
// eh-prebuilt: _ZL12named_returnv
extern "C" int printf(const char *, ...);

static unsigned long long hash = 1469598103934665603ull;
static void say(const char *text, int a = 0, int b = 0)
{
    printf(text, a, b);
    for (const char *p = text; *p; p++)
        hash = (hash ^ (unsigned char)*p) * 1099511628211ull;
    hash = (hash ^ (unsigned)a) * 1099511628211ull;
    hash = (hash ^ (unsigned)b) * 1099511628211ull;
}

static int step, throw_at;
static void may_throw()
{
    if (step++ == throw_at) {
        say("throw ");
        throw 1;
    }
}

struct T {
    int v;
    T(int x) : v(x)
    {
        may_throw();
        say("T%d ", v);
    }
    T() : v(9)
    {
        may_throw();
        say("T9 ");
    }
    T(const T &o) : v(o.v + 100)
    {
        may_throw();
        say("C%d ", v);
    }
    ~T() { say("~%d ", v); }
};
struct [[clang::trivial_abi]] A {
    int v;
    A(int x) : v(x) { say("A%d ", v); }
    A(const A &o) : v(o.v + 100) { say("AC%d ", v); }
    ~A() { say("~A%d ", v); }
};
struct Pair {
    T first, second;
};

static int use(const T &a, int b = 0)
{
    may_throw();
    return a.v + b;
}
static int two(const T &a, const T &b)
{
    may_throw();
    return a.v + b.v;
}
static void arguments() { two(T(1), T(2)); }
static void by_value_call(T a, T b)
{
    may_throw();
    say("= %d ", a.v + b.v);
}
static void by_value() { by_value_call(T(1), T(2)); }
static void callee_destroys(A a, A b)
{
    may_throw();
    say("= %d ", a.v + b.v);
}
static int value(int v)
{
    may_throw();
    return v;
}
static void trivial_abi() { callee_destroys(A(1), A(value(2))); }
static void conditional()
{
    for (int i = 0; i < 2; i++) {
        bool b = i && use(T(1)) > 0;
        int c = i ? use(T(2)) : use(T(3), use(T(4)));
        say("= %d %d ", b, c);
    }
    if (use(T(5)) && use(T(6)))
        may_throw();
}
static void loops()
{
    for (int i = 0; i < use(T(2)); i += use(T(1)))
        may_throw();
    switch (use(T(3))) {
    case 3:
        may_throw();
        break;
    }
}
static void extended()
{
    const T &r = T(use(T(1)));
    T &&s = T(2);
    may_throw();
    say("= %d %d ", r.v, s.v);
}
static void arrays()
{
    T a[3];
    T b[2][2] = {{1, 2}, {3, 4}};
    may_throw();
}
static void aggregates()
{
    Pair p{1, 2};
    Pair q[2] = {{3, 4}, {5, 6}};
    may_throw();
}
static void allocated()
{
    Pair *p = new Pair{1, 2};
    delete p;
}
struct Members {
    T a[2];
    T b{3};
    Members() : a{1, 2} { may_throw(); }
};
struct Defaulted {
    T a[3];
    T b;
    Defaulted() {}
};
struct Copied {
    T a[3] = {1, 2, 3};
};
struct Delegates {
    T a{1};
    Delegates(int) {}
    Delegates() : Delegates(0) { may_throw(); }
};
static void members()
{
    Members m;
    Defaulted e;
    Delegates d;
}
static void copies()
{
    Copied c;
    Copied d(c);
}
static Pair named()
{
    T before(1);
    Pair result{2, 3};
    may_throw();
    return result;
}
static void named_return() { Pair p = named(); }

static void run(const char *name, void (*f)())
{
    for (int k = 0;; k++) {
        step = 0;
        throw_at = k;
        say(name);
        say(" %d: ", k);
        try {
            f();
        } catch (int) {
            say("caught\n");
            continue;
        }
        say("\n");
        return;
    }
}

int main()
{
    run("arguments", arguments);
    run("by_value", by_value);
    run("trivial_abi", trivial_abi);
    run("conditional", conditional);
    run("loops", loops);
    run("extended", extended);
    run("arrays", arrays);
    run("aggregates", aggregates);
    run("allocated", allocated);
    run("members", members);
    run("copies", copies);
    run("named_return", named_return);
    printf("%llu\n", hash);
    return hash != 2354633914752187627ull;
}
