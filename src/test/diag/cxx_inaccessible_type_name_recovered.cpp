/* [class.access]: a private member type named in a declaration outside
   its class is an error, and the declaration stands ([impl.clang] the
   template is declared, its specialization finds it) */
/* diag-differs: clang reports the parameter first, with notes at the typedef */
class A { typedef int I; };
template<typename T> A::I g2(A::I i) { return i; }
template <> A::I g2<char>(A::I i);
int x = undeclared;
