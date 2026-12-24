/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.constexpr]/3, [impl.clang]: a function reported for a variable of
   non-literal type is no constexpr function: its uses are not reported
   again */
consteval bool f(int n) { int v[n]; return true; }
static_assert(f(1));
constexpr int g(int n) { int v[n]; v[0] = 1; return v[0]; }
static_assert(g(1) == 1);
struct N { N(); ~N(); };
constexpr int h() { N n; return 1; }
static_assert(h());
constexpr int k() { static int n; return 1; }
static_assert(k());
constexpr int m() { return zz; }
static_assert(m());
constexpr int p() { int x = 3; x.y; return x; }
static_assert(p() == 3);
constexpr int q = p();
constexpr int r() { N n; return zz; }
static_assert(r());
int arr[m()];
constexpr int mm() { return m(); }
static_assert(mm());
