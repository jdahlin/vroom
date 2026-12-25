/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.prim.lambda.capture]/15: an implicit capture by copy in a generic lambda uses the copy constructor where the
// lambda is written, which is defined for it
extern "C" int printf(const char *, ...);
template <class T, int N> struct Vec {
    T v[N]; Vec() : v() {} Vec(const Vec &o) { for (int i = 0; i < N; i++) v[i] = o.v[i] + 1; }
    int sum() const { int s = 0; for (int i = 0; i < N; i++) s += v[i]; return s; }
};
template <class F> int call(F f) { return f(1) + f('b'); }
int main() { Vec<int, 3> a; a.v[1] = 4; printf("%d\n", call([=](auto x) { return a.sum() + (int)sizeof(x); })); }
