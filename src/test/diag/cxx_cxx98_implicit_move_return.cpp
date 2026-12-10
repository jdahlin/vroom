/* diag-flags: -std=c++98 -Wno-c++11-extensions */
/* [ext.clang] before C++11 a returned local is moved as C++11's
   [class.copy.elision]/3 says when a constructor takes it as an rvalue:
   the move constructor is chosen, deleted copy or not */
/* diag-differs: clang points at the operand, vcc at the return */
struct A1 { A1(); A1(A1 &&); A1(const A1 &) = delete; };
A1 f() { A1 a; return a; }
struct D : A1 {};
A1 g() { D d; return d; }
struct B { B(); B(B &&) = delete; B(const B &); };
B h() { B b; return b; }
