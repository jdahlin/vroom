// [temp.variadic]/5 with [dcl.init]: `T x(args...)` in a specialization, where
// the expansion has one element or none, for a scalar and for a class with
// only implicit constructors
extern "C" int printf(const char *, ...);

struct P { int a, b; };
template <class T> T &&fw(T &t) { return static_cast<T &&>(t); }

template <class Type> struct V {
    Type d[4];
    int n = 0;
    template <class... Args> void push(Args &&...args) {
        Type copy(fw<Args>(args)...);
        d[n++] = static_cast<Type &&>(copy);
    }
};

int main()
{
    V<P> p;
    p.push(P{1, 2});
    p.push();
    V<int> i;
    i.push(3);
    i.push();
    printf("%d %d %d %d %d %d\n", p.d[0].a, p.d[0].b, p.d[1].a, p.d[1].b,
           i.d[0], i.d[1]);
    return 0;
}
