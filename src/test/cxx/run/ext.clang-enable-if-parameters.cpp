/* [ext:clang_enable_if]: a constructor's condition on its parameters is
   evaluated per call with them bound to the arguments, and removes the
   constructor where it does not hold; beside it a variadic constructor
   (abseil's FormatSpecTemplate) */
extern "C" int printf(const char *, ...);

constexpr int directives(const char *s)
{
    int n = 0;
    while (*s)
        if (*s++ == '%')
            n++;
    return n;
}

template <int N> struct Spec {
    int chosen;
    Spec(...) __attribute__((enable_if(true, "Bad call trap"),
                             unavailable("not constant")));
    Spec(const char *s)
        __attribute__((enable_if(directives(s) == N, "bad format trap")))
        : chosen(N * 10 + directives(s))
    {
    }
};

struct Which {
    int chosen;
    Which(const char *s) __attribute__((enable_if(directives(s) == 0, "")))
        : chosen(1)
    {
        (void)s;
    }
    Which(const void *) : chosen(2) {}
};

struct Count {
    int total;
    Count(int n, ...) : total(0)
    {
        __builtin_va_list list;
        __builtin_va_start(list, n);
        for (int i = 0; i < n; i++)
            total += __builtin_va_arg(list, int);
        __builtin_va_end(list);
    }
};

static int take(const Spec<1> &s) { return s.chosen; }

int main()
{
    Spec<2> two("%d and %d");
    printf("%d %d\n", two.chosen, take("one %s"));
    printf("%d %d\n", Which("plain").chosen, Which("%d").chosen);
    Count c(3, 1, 2, 39);
    printf("%d %d\n", c.total, Count(0).total);
    return 0;
}
