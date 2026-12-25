/* cxx-run-flags: -std=c++20 -fexceptions */
/* cxx-run-requires: os!=windows */
/* cxx-run-xfail: TODO.md R24-86, the old analysis refuses an unnamed handler that catches a class by value */
/* [temp.inst]/4, [class.dtor]/12: an instantiation needs the destructors and virtual functions of the
   classes its new-, delete-, throw-expressions, destructor calls and variables name, also when these
   depend on no template parameter: each class here is named in a template only */
using size_t = decltype(sizeof 0);
namespace std
{
struct destroying_delete_t {
    explicit destroying_delete_t() = default;
};
} // namespace std
inline void *operator new(size_t, void *p) noexcept { return p; }
static int gone[40];
template <int N> struct D {
    int v = N;
    ~D() { gone[N]++; }
};
template <int N> struct V {
    virtual int f() { return N; }
    virtual ~V() { gone[N]++; }
};
template <int N> struct Within {
    D<N> d;
};
struct Destroying {
    int v = 0;
    ~Destroying() { gone[30]++; }
    void operator delete(Destroying *p, std::destroying_delete_t)
    {
        gone[31]++;
        p->~Destroying();
        ::operator delete(p);
    }
};
template <class T> int expressions()
{
    delete new D<1>;
    auto *p = new D<2>;
    p->~D();
    ::operator delete(p);
    V<3> *v = new V<3>;
    int got = v->f();
    delete v;
    delete[] new D<4>[2];
    delete new Within<5>;
    alignas(D<6>) unsigned char room[sizeof(D<6>)];
    D<6> *placed = new (room) D<6>();
    placed->D<6>::~D();
    delete new Destroying;
    delete new const D<7>{8};
    return got;
}
template <class T> struct Members {
    D<8> *first = new D<8>;
    D<9> *second;
    Members() : second(new D<9>) {}
    ~Members()
    {
        delete first;
        delete second;
    }
};
template <class T> int defaulted(int x = (delete new D<10>, 1)) { return x; }
template <class T> void lambdas()
{
    [] { delete new D<11>; }();
    [](auto) { delete new D<12>; }(1);
    [](D<13>) {}({});
}
template <class T> void thrown()
{
    try {
        throw D<14>();
    } catch (D<14> &) {
    }
    try {
        throw Within<15>();
    } catch (Within<15>) {
    }
}
template <class T> void variables()
{
    auto [a] = Within<16>();
    static_cast<void>(a);
    const D<17> &bound = D<17>();
    static_cast<void>(bound);
    D<18> array[2];
    for (D<19> once; once.v; once.v = 0)
        ;
    if (D<20> held; held.v)
        return;
}
template <class T> D<21> returns(D<22>) { return {}; }
struct Taking {
    template <class T> Taking(T, D<23>, D<24> = {}) {}
};

int main()
{
    if (expressions<int>() != 3)
        return 1;
    {
        Members<int> m;
    }
    defaulted<int>();
    lambdas<int>();
    thrown<int>();
    variables<int>();
    returns<int>({});
    Taking taking(1, {});
    static_cast<void>(taking);
    const int expected[] = {0, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 2, 1, 1, 1, 1, 1, 1};
    for (int i = 0; i < 25; i++)
        if (gone[i] != expected[i])
            return 10 + i;
    if (gone[30] != 1 || gone[31] != 1)
        return 2;
    return 0;
}
