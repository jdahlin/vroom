/* [ext:clang_source_location]: a builtin in a default member initializer
   names the constructor that uses it: a constructor template's
   specialization and each constructor of a class of several such members */
extern "C" int printf(const char *, ...);

template <class T> struct A {
    int first = __builtin_LINE();
    int second = __builtin_LINE();
    template <class U> A(U) {}
    A(T, T) {}
    A(T, T, T) : second(1) {}
};

struct B {
    int first = __builtin_LINE();
    union {
        int second = __builtin_LINE();
        char c;
    };
    B() = default;
    B(int) {}
    B(int, int) : first(2) {}
    template <class U> B(U *) {}
};

struct C : B {
    using B::B;
};

template <class T> struct D : A<T> {
    const char *name = __builtin_FUNCTION();
    int own = __builtin_LINE();
    template <class U> D(U u) : A<T>(u) {}
};

int main()
{
    int i = 0;
    A<int> a(1), b(2L), c(1, 2), d(1, 2, 3);
    printf("%d %d, %d %d, %d %d, %d %d\n", a.first, a.second, b.first, b.second,
           c.first, c.second, d.first, d.second);
    B e, f(1), g(1, 2), h(&i);
    printf("%d %d, %d %d, %d %d, %d %d\n", e.first, e.second, f.first, f.second,
           g.first, g.second, h.first, h.second);
    C j(1), k(1, 2), l(&i);
    printf("%d %d, %d %d, %d %d\n", j.first, j.second, k.first, k.second,
           l.first, l.second);
    D<int> m(1);
    printf("%d %d %s %d\n", m.first, m.second, m.name, m.own);
}
