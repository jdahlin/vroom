/* diag-vxx-flags: -std=c++20 -fsema2 -fno-exceptions */
/* sema2: [ext:gnu_no_exceptions]: try and throw are errors with
   -fno-exceptions, unevaluated and unused too, a template's in each
   specialization, and a system header's are not */
# 100 "system.h" 3
inline void in_system() { try { throw 1; } catch (...) {} }
#define MACRO_THROW throw 2
template <class T> void sys_t() { throw T(); }
# 8 "sema2-no-exceptions-ill-formed.cpp"
inline void unused() { throw 1; }
template <class T> void t1() { throw 2; }
template <class T> void t2(T x) { throw x; }
template <class T> void t3() { try {} catch (...) {} }
constexpr bool a = noexcept(throw 1);
using U = decltype(throw 3);
static_assert(sizeof((throw 4, 1)));
void d() { if constexpr (false) throw 5; }
template <class T> void e() { if constexpr (sizeof(T) == 0) { throw 6; } }
template void e<int>();
void f() { try { } catch (int) {} }
void g() { throw; }
struct S { S() try : x(0) {} catch (...) {} int x; };
void h() { auto l = [] { throw 7; }; }
void i() { MACRO_THROW; }
void j() { sys_t<int>(); }
bool k = requires { throw 8; };
template <class T> void u1() { throw 2; }
template void u1<int>();
template <class T> void u2() { try {} catch (...) {} }
template void u2<int>();
