/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.prim.lambda.capture]/7, [temp.inst]: decltype names a variable around a generic lambda, which captures nothing
struct A{}; struct B{};
template<class F> int ap(F f) { return f(A{}); }
template<class F> int sw1(F f) { auto v = f; using R = decltype(v(A{})); return ap([&](const A& a) -> R { return v(a); }); }
template<class F> int sw2(F f) { auto v = f; using R = decltype(v(A{})); return ap([&]<class T>(const T& a) -> R { return v(a); }); }
template<class F> int sw3(F f) { auto v = f; using R = decltype(v(A{})); return ap([&](const auto& a) { R r = v(a); return r; }); }
template<class F> int sw4(F f) { auto v = f; return ap([&](const auto& a) -> decltype(v(A{})) { return v(a); }); }
struct S { template<class F> decltype(auto) sw5(F&& f) const { auto v = f; using R = decltype(v(A{})); return ap([&]<class T>(const T& a) -> R { return v(a); }); } 
 template<class F> decltype(auto) sw6(F&& f) const; };
template<class F> decltype(auto) S::sw6(F&& f) const { auto v = f; using R = decltype(v(A{})); return ap([&]<class T>(const T& a) -> R { return v(a); }); }
template<class... F> decltype(auto) sw7(F&&... f) { auto v = (f, ...); using R = decltype(v(A{})); return ap([&](const A& a) -> R { return v(a); }); }
template<class F> decltype(auto) sw8(F&& f) { auto v = f; using R = decltype(v(A{})); return ap([&](const A& a) -> R { return v(a); }); }
int main() { auto g = [](const auto& x) { return int(sizeof(x)); }; return sw1(g) + sw2(g) + sw3(g) + sw4(g)
 + S().sw5(g) + S().sw6(g)
 + sw7(g) + sw8(g) - 8; }
