/* diag-flags: -std=c++98 */
/* [class.mem]/6: a member function's exception specification is a
   complete-class context: throw(T) names a type declared later in the
   class, analysed at its closing } */
struct A {
  void f() throw(T) {}
  void g() throw(T, int);
  struct T {};
};
void h(A &a) { a.f(); a.g(); }
int x = undeclared;
