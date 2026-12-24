/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: what a const_cast of a pointer to member does not perform, and the casts that would cast away constness ([expr.const.cast]); clang accepts the third, against [expr.static.cast]/12 (GCC refuses it) */
struct B {};
struct D : B {};
int B::*a(const int B::*p) { return static_cast<int B::*>(p); }
int B::*b(const int B::*p) { return reinterpret_cast<int B::*>(p); }
int B::*c(const int D::*p) { return static_cast<int B::*>(p); }
int D::*d(const int B::*p) { return const_cast<int D::*>(p); }
long B::*e(const int B::*p) { return const_cast<long B::*>(p); }
using F = void (B::*)();
F f(void (B::*p)() const) { return const_cast<F>(p); }
int B::*g() { return const_cast<int B::*>(nullptr); }
int *h(const int B::*p) { return const_cast<int *>(p); }
int B::*i(int *p) { return const_cast<int B::*>(p); }
