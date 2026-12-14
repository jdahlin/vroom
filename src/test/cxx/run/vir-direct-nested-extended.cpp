// [class.temporary]/6: a temporary a reference member of an aggregate
// variable binds to lives with the variable, also after a statement
// expression in an earlier initializer declares an initialized aggregate of
// its own.
/* cxx-run-vflags: -fvir-cxx=only */
static int dead;

struct Temporary {
    int v;
    ~Temporary()
    {
        ++dead;
    }
};

struct Inner {
    int y;
};

struct Outer {
    int x;
    const Temporary &r;
};

__attribute__((noinline)) int held()
{
    Outer o{({
                Inner i{1};
                i.y;
            }),
            Temporary{2}};
    return dead * 10 + o.x;
}

int main()
{
    if (held() != 1)
        return 1;
    return dead != 1;
}
