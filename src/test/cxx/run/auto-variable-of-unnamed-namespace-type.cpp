/* cxx-run-flags: -std=c++11 */
// [basic.link]: a namespace-scope variable deduced (auto) to a type of
// an unnamed namespace, or an unnamed class, cannot be named in another
// translation unit: its symbol is local, as when the type is written.
namespace {
struct X {
  int v;
};
}
namespace pr14776 {
X a = X();
auto b = X();
auto c = [] { return 5; };
}
struct {
  int w;
} unnamed = {7};
auto d = unnamed;
int main() {
  pr14776::b.v = 3;
  return pr14776::a.v + pr14776::b.v + pr14776::c() + d.w == 15 ? 0 : 1;
}
