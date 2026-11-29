// [except.ctor]/1: the temporaries of an if's or switch's condition are destroyed when an exception unwinds
// out of it.  Every construction and destruction and their order is hashed, throwing at each step in turn;
// 8441743286642629023 is clang++'s.
extern "C" int printf(const char *, ...);
static unsigned long long hash = 1469598103934665603ull;
static void note(int k) { hash = (hash ^ (unsigned)k) * 1099511628211ull; }
static int step, throw_at = -1, live, leaked;
static void maybe()
{
    if (step++ == throw_at) {
        note(1);
        throw 1;
    }
}
struct T {
    int v;
    T(int v) : v(v)
    {
        maybe();
        ++live;
        note(1000 + v);
    }
    ~T()
    {
        --live;
        note(2000 + v);
    }
    explicit operator bool() const
    {
        maybe();
        return v != 0;
    }
};
static T mk(int v) { return T(v); }
template <class F> static void run(F f)
{
    for (int k = 0; k < 14; k++) {
        step = 0;
        throw_at = k;
        live = 0;
        try {
            f();
        } catch (int) {
            note(2);
        }
        leaked += live != 0;
    }
}
int main()
{
    run([] { if (T(1) && mk(2)) { T u(3); } else { T w(4); } T z(9); });
    run([] { switch (T(1).v + mk(2).v) { case 3: { T u(2); break; } default: break; } T z(9); });
    run([] { if (T t = mk(T(1).v)) { T u(2); } });
    run([] { int i = 0; while (T t = mk(T(i < 2).v)) { i++; T u(i); } });
    run([] { if (T i(1); T(i.v).v) { T u(2); } });
    printf("%llu leaked %d\n", hash, leaked);
    return !(hash == 8441743286642629023ull && !leaked);
}
