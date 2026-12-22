/* cxx-run-flags: -std=c++20 -fsema2 -finstrument-functions */
/* cxx-run-requires: os!=windows */
/* sema2: the hooks at each function's entry and returns, implicit
   constructors and destructors, deleting destructors and results of class
   type among them, and not of a function declared no_instrument_function. */
extern "C" int printf(const char *, ...);
#define NO __attribute__((no_instrument_function))
static int entered, left, depth, unbalanced;
static void *current[64];
extern "C" NO void __cyg_profile_func_enter(void *f, void *site)
{
    entered++;
    current[depth++] = f;
    if (!site)
        unbalanced++;
}
extern "C" NO void __cyg_profile_func_exit(void *f, void *)
{
    left++;
    if (current[--depth] != f)
        unbalanced++;
}
NO static void report(const char *what)
{
    printf("%s %d %d %d\n", what, entered, left, unbalanced);
    entered = left = 0;
}
struct Pair {
    long a, b;
};
struct Large {
    long v[9];
};
struct Member {
    int v;
    Member() : v(3)
    {
    }
    Member(const Member &o) : v(o.v + 1)
    {
    }
    ~Member()
    {
        v = 0;
    }
    NO int quiet()
    {
        return v;
    }
    virtual int loud()
    {
        return v;
    }
};
struct Implicit {
    Member m;
    int x = 4;
};
struct Derived : virtual Member {
    int loud() override
    {
        return 9;
    }
};
struct Virtual {
    virtual ~Virtual()
    {
    }
};
Pair pair(long a)
{
    return {a, a + 1};
}
Large large(long a)
{
    return {{a}};
}
template <class T> NO T quiet(T t)
{
    return t;
}
template <class T> T loud(T t)
{
    return t;
}
[[gnu::always_inline]] inline int inlined(int a)
{
    return a + 1;
}
double real(double d)
{
    if (d > 1)
        return d;
    return -d;
}
int main()
{
    report("start");
    Pair p = pair(1);
    report("pieces");
    Large l = large(2);
    report("memory");
    {
        Implicit i;
        Implicit j = i;
        report("implicit");
    }
    report("destroyed");
    {
        Derived d;
        Member &m = d;
        report("virtual base");
        m.loud();
    }
    report("destroyed");
    {
        Virtual *v = new Virtual;
        delete v;
    }
    report("deleting");
    {
        Member m;
        m.quiet();
    }
    report("quiet member");
    quiet(1);
    report("quiet");
    loud(1);
    report("loud");
    inlined(2);
    report("inlined");
    real(3);
    real(0);
    report("real");
    auto lambda = [](int a) { return a; };
    lambda(3);
    report("lambda");
    int (*f)(int) = lambda;
    f(4);
    report("invoker");
    return p.a + l.v[0] == 3 ? 0 : 1;
}
