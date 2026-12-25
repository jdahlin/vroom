/* cxx-run-flags: -std=c++20 -fsema2 */
// (-fsema2, also where the previous analysis is the default: that one refuses a
// subscript here, or takes the dangling references for constants)
// [class.temporary]/6.3, /6.5: a reference bound to an element of an array in a
// temporary, by a subscript, or to a member by .*, extends the whole temporary,
// also in a constant expression.
extern "C" int printf(const char *, ...);
struct D { int v; D(int n) : v(n) {} ~D() { printf("~%d ", v); } };
struct W { D d; D a[2]; W(int n) : d(n), a{n + 1, n + 2} {} };
struct L { int a[2]; };
static constexpr const int &sc = L{{4, 5}}.a[1];
struct P { int n; };
static constexpr const int &sp = P{6}.*&P::n;
int main() {
  int i = 1; int D::*pm = &D::v; D W::*pw = &W::d;
  { const D &x = W(10).a[i]; const int &y = i[W(20).a].v; printf("[%d %d %d %d]\n", x.v, y, sc, sp); } printf("\n");
  { const D &z = W(30).*pw; printf("[%d]\n", z.v); } printf("\n");
  { using A = D[2]; const D &z = A{{1},{2}}[1]; printf("[%d]\n", z.v); } printf("\n");
  { const D &z = W(40).a[W(50).a[0].v - 51]; printf("[%d]\n", z.v); } printf("\n");
  { static const D &z = W(60).a[i]; printf("[%d]\n", z.v); }
}
