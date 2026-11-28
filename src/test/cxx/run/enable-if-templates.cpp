/* clang's enable_if(true, "") on function templates, as libc++'s
   __math::fpclassify (_LIBCPP_PREFERRED_OVERLOAD), and on members: another
   function than the one without, preferred to it, mangled with
   Ua9enable_ifILb1EE after the name and its template arguments. */
extern "C" int printf(const char *, ...);

#define PREFERRED __attribute__((__enable_if__(true, "")))

namespace math
{
PREFERRED int classify(float)
{
    return 1;
}
template <class T, int = 0> PREFERRED int classify(T)
{
    return 2;
}
} // namespace math

template <class T> int both(T)
{
    return 3;
}
template <class T> PREFERRED T both(T)
{
    return 4;
}

template <class T> int mixed(T)
{
    return 5;
}
PREFERRED int mixed(int)
{
    return 6;
}

/* a non-template without it stays better than a template with it */
int plain(int)
{
    return 7;
}
template <class T> PREFERRED int plain(T)
{
    return 8;
}

__attribute__((abi_tag("q"))) PREFERRED int tagged(int)
{
    return 9;
}
template <class T> __attribute__((abi_tag("q"))) PREFERRED T tagged_of(T x)
{
    return x;
}

PREFERRED int counted(int)
{
    static int calls = 0;
    return ++calls;
}

struct S {
    PREFERRED S()
    {
    }
    int pick(int)
    {
        return 1;
    }
    PREFERRED int pick(int)
    {
        return 2;
    }
    PREFERRED static int of(int)
    {
        return 3;
    }
    template <class T> PREFERRED T twice(T x)
    {
        return x + x;
    }
};

template <class T> struct C {
    PREFERRED int get(T)
    {
        return 4;
    }
    template <class U> PREFERRED U same(U x)
    {
        return x;
    }
};

int main()
{
    S s;
    C<int> c;
    printf("%d %d\n", math::classify(1.f), math::classify(1));
    printf("%d %d %d\n", both(0), mixed(0), plain(0));
    printf("%d %d %d\n", tagged(0), tagged_of(10), counted(0));
    printf("%d %d %ld\n", s.pick(0), S::of(0), s.twice(5L));
    printf("%d %ld\n", c.get(0), c.same(6L));
    return 0;
}
