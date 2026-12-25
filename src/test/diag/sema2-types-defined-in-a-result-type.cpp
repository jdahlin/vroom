/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct]/13: "Types shall not be defined in return or parameter types", of
   each declarator, whatever specifiers its own parameters have; and what is
   known of a declaration's specifiers does not reach the type-ids in them */
struct X1 {} (*a1)(int), f1();
enum E2 { e2 } *(*a2)();
typedef struct X3 {} F3();
struct S { struct X4 {} f4(); struct X5 {} (*m)(int); };
void h() { struct X6 {} *q, f6(); }
template <class T> struct W {};
template <auto (*P)() -> auto> struct Q1 {};
template <W<auto (*)() -> auto> P> struct Q2 {};
template <class T> struct D { enum E : T::type; };
using A = auto;
