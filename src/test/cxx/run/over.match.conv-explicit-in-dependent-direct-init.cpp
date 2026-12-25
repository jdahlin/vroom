/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.conv]/1, [class.conv.fct]/2: a dependent value in parentheses direct-initializes: an explicit
// conversion function is a candidate in the instantiation too (gtest's AssertionResult)
extern "C" int printf(const char *, ...);
struct O { int n; explicit operator bool() const { return n != 0; } explicit operator int() const { return n; } };
struct R { template <class T> requires true explicit R(const T &t) : ok(t) {} bool ok; };
template <class T> int as_int(const T &t) { int n(t); return n + int(t); }
struct Q { int &r; template <class T> explicit Q(T &t) : r(t) {} };
int main() { int i = 8; Q q(i); q.r++; printf("%d %d %d %d\n", R(O{3}).ok, R(O{0}).ok, as_int(O{4}), i); }
