/* diag-vpp-flags: -std=c++98 -Wno-c++11-extensions */
/* [ext.clang] before C++11 a declared move constructor or move assignment
   operator (&& an extension) deletes no implicit copy member: the copy
   constructor is declared beside the move one, and an lvalue is copied */
struct M { M(); M(M &&); };
M a;
M b(a);
M c((M &&)a);
struct P { P(); P(P &&); P(const P &); };
P p1;
P p2(p1);
int error = undeclared;
