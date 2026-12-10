/* [namespace.udecl]/7: a using-declaration that names a class member is a
   member-declaration, with typename too */
/* diag-differs: clang words it "using declaration cannot refer to class member" */
struct A { typedef int T; };
using typename A::T;
