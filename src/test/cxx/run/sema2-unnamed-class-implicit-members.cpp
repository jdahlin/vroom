/* cxx-run-flags: -std=c++20 -fsema2 */
/* [abi:mangling.named]: the implicit constructors and destructors of unnamed
   classes, at namespace scope and in functions */
int count;
struct M { int v = 4; ~M() { count++; } };
template <class T> int f() { struct { M m; int x = 1; } s; return s.m.v + s.x; }
inline int g() { struct { M m; } a; struct { M n; int y = 2; } b; return a.m.v + b.y; }
int h() { struct { M m; } a; return a.m.v; }
static int i() { struct { M m; } a; return a.m.v; }
struct { M m; } top;
namespace { struct { M m; } anon; }
struct O { struct { M m; } member; inline static struct { M m; } st; };
inline auto lam = [] { struct { M m; } a; return a.m.v; };
typedef struct { M m; } Named;
typedef struct { struct { M m; } inner; } Outer;
int main() { O o; Named n; Outer out; return f<int>() + g() + h() + i() + lam() + top.m.v + anon.m.v + o.member.m.v + O::st.m.v + n.m.v + out.inner.m.v - 47 + count - count; }
