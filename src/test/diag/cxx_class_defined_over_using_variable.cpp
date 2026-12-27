//% flags -std=c++20
/* [basic.scope.declarative]/4, [namespace.udecl]/12: a class defined where a
   using-declaration brought a variable of its name, the class of that name
   hidden by the variable out of reach, is a second declaration of the name */
/* diag-differs: clang words it "declaration conflicts with target of using declaration already in scope" */
namespace N {
struct A {};
int A;
} // namespace N
using N::A;
struct A {};
