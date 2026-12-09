// [stmt.dcl]/3 a static local never referred to is still initialized, once,
// the first time control passes its declaration
/* cxx-run-vflags: -fvir-cxx=only */
static int constructed;

struct Counted {
    Counted() { constructed++; }
};

__attribute__((noinline)) void pass(int x)
{
    if (x > 0) {
        static Counted unused;
    }
}

int main()
{
    pass(0);
    if (constructed != 0)
        return 1;
    pass(1);
    pass(2);
    return constructed != 1;
}
