// A member function's definition, instantiated from the front end's queue,
// appends the member definitions of further specializations to that queue
// while it is walked: each is defined once ([temp.inst]/4,
// [basic.def.odr]/1).
extern "C" int printf(const char *, ...);

template <int N> struct leaf {
    int a();
    int b();
    int c();
    int d();
};
template <int N> int leaf<N>::a() { return N; }
template <int N> int leaf<N>::b() { return N + 1; }
template <int N> int leaf<N>::c() { return N + 2; }
template <int N> int leaf<N>::d() { return N + 3; }

template <int N> struct node {
    int a();
    int b();
    int c();
    int d();
};
// each definition instantiates a class and uses one of its members
template <int N> int node<N>::a() { return leaf<4 * N>().a(); }
template <int N> int node<N>::b() { return leaf<4 * N + 1>().b(); }
template <int N> int node<N>::c() { return leaf<4 * N + 2>().c(); }
template <int N> int node<N>::d() { return leaf<4 * N + 3>().d(); }

template <int N> int sum()
{
    node<N> x;
    int s = x.a() + x.b() + x.c() + x.d();
    if constexpr (N > 0)
        s += sum<N - 1>();
    return s;
}

int main()
{
    printf("%d\n", sum<99>());
}
