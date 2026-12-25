/* cxx-run-flags: -std=c++20 -fsema2 -ftrivial-auto-var-init=zero */
/* sema2: automatic variables are zeros before their initialization: scalars,
   arrays, members a constructor leaves out, an object made in the caller's
   storage, one a switch jumps to, a variable length array and alloca's. */
extern "C" int printf(const char *, ...);
[[gnu::noinline]] void use(void *p)
{
    asm volatile("" : : "r"(p) : "memory");
}
[[gnu::noinline]] void dirty()
{
    volatile unsigned char s[2048];
    for (int i = 0; i < 2048; i++)
        s[i] = 0xa5;
}
struct Constructed {
    int set, unset;
    Constructed() : set(1)
    {
    }
};
struct Pair {
    int a;
    long b;
};
struct Big {
    long v[10];
};
template <class T> [[gnu::noinline]] T tmpl()
{
    T t;
    use(&t);
    return t;
}
[[gnu::noinline]] Big named()
{
    Big b;
    use(&b);
    return b;
}
[[gnu::noinline]] int skipped(int n)
{
    __attribute__((uninitialized)) int a[4];
    int s = 1;
    switch (n) {
    case 1: {
        int k;
        use(&k);
        s += k;
    } break;
    default:
        float f;
        use(&f);
        s += f;
    }
    a[0] = 0;
    use(a);
    return s + a[0];
}
int main()
{
    dirty();
    {
        int one;
        long list[8];
        Constructed c;
        double d;
        void *p;
        bool b;
        use(&one);
        use(list);
        use(&c);
        use(&d);
        use(&p);
        use(&b);
        printf("%d %ld %d %d %g %d %d\n", one, list[5], c.set, c.unset, d,
               p == 0, b);
    }
    dirty();
    {
        int n = 20;
        long list[n];
        use(list);
        printf("%ld\n", list[n - 1]);
    }
    dirty();
    {
        long *a = (long *)__builtin_alloca(200);
        use(a);
        printf("%ld\n", a[7]);
    }
    dirty();
    printf("%d %ld\n", tmpl<int>(), tmpl<Pair>().b);
    dirty();
    printf("%ld %d %d\n", named().v[8], skipped(1), skipped(2));
    auto f = [] {
        int x;
        use(&x);
        return x;
    };
    dirty();
    printf("%d\n", f());
}
