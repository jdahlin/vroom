// Directly built C++ functions inline small callees on VIR
// (vir/inline.cpp): a template through references, a callee's callee, a
// record passed in memory, and a callee at an invoke.
// ROW: none
// TARGETS: x64 a64
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only -fexceptions
// CHECK: _Z5clampi: select
// CHECK-NOT: _Z5clampi: call
// CHECK-NOT: _Z7recordsl: call
// CHECK-NOT: _Z6scopedPii: (call|invoke) @\S*twice
// CHECK: _Z6scopedPii: invoke @\S*may_throw
// CHECK-NOT: _Z5halfsj: udiv
template <class T> const T &lesser(const T &a, const T &b)
{
    return b < a ? b : a;
}
template <class T> const T &bounded(const T &v, const T &high)
{
    return lesser(v, high);
}
int clamp(int x)
{
    return bounded(x, 255);
}

struct Big {
    long a, b, c;
};
static inline long sum(Big x)
{
    x.a++;
    return x.a + x.b + x.c;
}
long records(long k)
{
    Big g{k, 2, 3};
    return sum(g) + g.a;
}

void may_throw(int);
struct Count {
    int *n;
    ~Count()
    {
        ++*n;
    }
};
static inline void twice(int a, int b)
{
    may_throw(a + b);
}
void scoped(int *drops, int i)
{
    Count c{drops};
    twice(i, 1);
}

template <unsigned N> unsigned half(unsigned x)
{
    return x / (N / 2);
}
unsigned halfs(unsigned x)
{
    return half<64>(x);
}
