/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.copy.assign]/12: a trivial assignment copies the converted operand, in a constant expression too
struct X { int v; constexpr X(int i) : v(i) {} };
constexpr int h() { X r(3); r = 1; return r.v; }
constexpr int hh = h();
constexpr int m() { X r(3); r = X(1); return r.v; }
constexpr int mm = m();
constexpr int f(const X& r) { return r.v; } constexpr int ff = f(1);
constexpr int n() { X r(3); r = (X&&)X(1); return r.v; } constexpr int nn = n();
constexpr int p() { X r(3); r = 1; return 2; } constexpr int pp = p();
constexpr int q() { X r(3); 1, r = 1; return 2; } constexpr int qq = q();
constexpr int s() { X r(3); (r = 1); return 2; } constexpr int ss = s();
constexpr int t() { X r(3); if ((r = 1).v) return 2; return 2;} constexpr int tt = t();
static_assert(hh == 1 && mm == 1 && ff == 1 && nn == 1 && pp == 2 && qq == 2 && ss == 2 && tt == 2);
int main() { return h() - 1; }
