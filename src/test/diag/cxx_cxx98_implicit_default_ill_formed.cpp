/* diag-vpp-flags: -std=c++98 */
/* C++03 has no deleted functions: an implicit default constructor whose
   definition is ill-formed is an error at its class where it is used
   (default-initialization); value-initialization calls it only when it is
   not trivial (CWG543); with a subobject that has no default constructor
   none matches, at the use (clang's behaviour) */
/* diag-differs: clang reports the class at its name, the new-expression
   at its type and a reference member left uninitialized at the member */
struct A { A(int); };
struct B : A { };
B b;
B *p = new B;
struct C { const int n; } c = C();
struct S { int &x; };
S f() { return S(); }
