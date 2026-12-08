/* cxx-run-vflags: -fvir-cxx=only */
// [class.temporary]/6: a temporary bound to a reference member in an aggregate's braced-init-list lives as
// long as the aggregate variable; from parentheses it does not.  vcc destroyed it at the end of the
// full-expression either way.
extern "C" int printf(const char *, ...);
struct T {
    int v;
    T(int v) : v(v) { printf("C%d\n", v); }
    ~T() { printf("D%d\n", v); }
};
struct W {
    const T &r;
    int x;
};
struct Two {
    W w;
    const T &second;
};
int main()
{
    {
        W w{T(1), 2};
        printf("a %d\n", w.r.v);
    }
    {
        Two t{{T(3), 4}, T(5)};
        printf("b %d %d\n", t.w.r.v, t.second.v);
    }
    {
        W w(T(6), 7);
        printf("c\n");
    }
    {
        W w = {T(8), T(9).v};
        printf("d %d\n", w.r.v);
    }
}
