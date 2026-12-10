/* diag-flags: -std=c++98 -pedantic-errors */
/* [ext:clang_later_edition_features] = default and = delete before C++11:
   -Wc++11-extensions at the keyword (errors under -pedantic-errors), the
   function defined all the same; [dcl.fct.def.default]/3: a destructor
   defaulted after its first declaration that would be deleted (a base's
   destructor is private) is ill-formed */
/* diag-differs: clang reports the destructor's error at the class */
struct A { A(); A(const A &) = default; void f() = delete; };
A::A() = default;
class B { ~B(); };
struct G : B { ~G(); };
G::~G() = default;
