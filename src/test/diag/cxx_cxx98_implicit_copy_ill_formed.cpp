/* diag-vpp-flags: -std=c++98 */
/* C++03 has no deleted functions: an implicit copy constructor whose
   definition is ill-formed (a member's copy constructor is private) is an
   error at its class where a copy uses it (clang's behaviour); a
   constructor template that binds the non-const lvalue better is chosen
   instead (CWG535) */
/* diag-differs: clang reports the class at the member */
class A { A(const A &); public: A(); };
class T1 { A a; };
void t(const T1 &x) { T1 y = x; }
struct T2 { A a; T2(); template <typename T> T2(T &); };
T2 u(T2 &x) { T2 y(x); return y; }
