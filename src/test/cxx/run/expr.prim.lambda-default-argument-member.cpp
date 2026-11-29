/* [expr.prim.lambda]: a lambda in a default argument of a member function
   only declared in its class (V8's
   SharedFunctionInfo::DiscardCompiledMetadata) */
extern "C" int printf(const char *, ...);

struct S {
    int apply(int v, int (*f)(int) = [](int x) { return x * 2; });
    int both(int (*f)(int) = [](int x) { return x + 1; },
             int (*g)(int) = [](int x) { return x + 2; });
    static int twice(int (*f)(int, int) = [](int a, int b) { return a + b; },
                     int (*g)() = [] { return 5; });
};

int S::apply(int v, int (*f)(int)) { return f(v); }

int S::twice(int (*f)(int, int), int (*g)()) { return f(g(), g()); }

int S::both(int (*f)(int), int (*g)(int)) { return f(1) * 10 + g(1); }

int main()
{
    S s;
    printf("%d %d %d\n", s.apply(21), S::twice(), s.both());
    return 0;
}
