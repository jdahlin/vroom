// [class.temporary]/6, [stmt.dcl]/3: a static declared in the initializer of
// a static reference leaves the outer one's temporaries its own
/* cxx-run-vflags: -fvir-cxx=only */
__attribute__((noinline)) int get()
{
    static int n;
    return ++n;
}

int outer()
{
    static const int &value = ({
        static int inner = get();
        get() + inner * 10;
    });
    return value;
}

int main()
{
    return outer() != 12 || outer() != 12;
}
