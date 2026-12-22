/* diag-vxx-flags: -std=c++20 -fsema2 --target=x86_64-linux-gnu */
/* [basic.fundamental]/12 long double and [ext:gnu_float128] __float128:
   literal ranges, overload resolution, narrowing and the operators that
   want integers */
using quad = __float128;
void g(long double);
void g(quad);
void h(int x, double d)
{
    g(d);
    g(x);
}
long double big = 1e5000L, tiny = 1e-5000L, fine = 1e4000L, sub = 1e-4950L;
int warned = 1e400L;
void narrow(long double l, quad q, double d)
{
    float a{l};
    double b{q};
    long double c{q};
    int e{l};
    quad f{l};
    long double i{d};
    float j{1e400L};
}
void operators(long double v)
{
    v % 2;
    v << 1;
    ~v;
    switch (v) {
    }
}
constexpr long double infinite = 1.0L / 0.0L;
constexpr int outside = (int)1e30L;
static_assert(__builtin_isnan(__builtin_nanl("")));
static_assert(0.1L != 0.1);
