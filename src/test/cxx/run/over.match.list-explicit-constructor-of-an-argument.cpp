/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.list]/1: V { { S { "x" } } } copies the S, whose constructor may be explicit; [impl.clang]: an
// explicit constructor is no conversion of a list
namespace std { template <class E> class initializer_list { const E *first; decltype(sizeof 0) count; public: constexpr decltype(sizeof 0) size() const { return count; } constexpr const E *begin() const { return first; } }; }
struct S { int n = 1; explicit S(const char *) {} };
struct V { int n = 0; V() = default; explicit V(unsigned long long) {} V(std::initializer_list<S> l) : n(int(l.size())) {} V(const V &) = default; };
V a() { return V { { S { "x" } } }; }
V b() { return { S { "x" }, S { "y" } }; }
struct K { int s; }; struct Agg { K value; };
struct X { X() {} explicit X(K) {} X(const X &) = default; };
int f(X &&) { return 10; } int f(Agg &&) { return 20; }
int h(X) { return 10; } int h(Agg) { return 20; }
template<class T> struct O { T t; O() {} template<class U = T> requires (!__is_same(__remove_cvref(U), O) && __is_constructible(T, U)) explicit(!__is_convertible(U, T)) O(U&& u) : t(static_cast<U&&>(u)) {} O(const O&) = default; O(O&&) = default;
 O& operator=(const O&) = default; O& operator=(O&&) = default; template<class U = T> requires (!__is_same(__remove_cvref(U), O) && __is_constructible(T, U)) O& operator=(U&& u) { t = static_cast<U&&>(u); return *this; } };
int main() { O<Agg> q; q = { K { 5 } }; return a().n + b().n + f({K{5}}) + h({K{5}}) + q.t.value.s - 48; }
