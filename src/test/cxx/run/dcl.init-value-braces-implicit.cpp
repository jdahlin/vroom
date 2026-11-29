/* [dcl.init.list]/3.5, [dcl.init]/8: T{} of a class that is no aggregate and
   whose default constructor is implicitly declared is value-initialized, so
   zero-initialized first, as T() is. */
extern "C" int printf(const char *, ...);

struct M {
    int get() { return v; }
    int w = 4;

private:
    int v;
};

__attribute__((noinline)) void dirty()
{
    volatile int a[64];
    for (int i = 0; i < 64; i++)
        a[i] = 77;
}

__attribute__((noinline)) void show()
{
    M m{};
    M n = {};
    M o = M{};
    printf("%d %d %d %d\n", m.get(), n.get(), o.get(), m.w);
}

int main()
{
    dirty();
    show();
}
