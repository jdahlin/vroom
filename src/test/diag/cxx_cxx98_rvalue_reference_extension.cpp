/* diag-flags: -std=c++98 -pedantic-errors */
/* [ext.clang] an rvalue reference before C++11: -Wc++11-extensions, an
   error under -pedantic-errors after which the declaration stands */
class A { A(const A &); A(A &&); };
struct C { C(C &&); };
int &&f();
C *p = 0;
int error = undeclared;
