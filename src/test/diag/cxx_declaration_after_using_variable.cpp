/* [namespace.udecl]/12, [basic.scope.declarative]/4: a variable declared
   where a using-declaration brought another variable of the name */
/* diag-differs: clang words it "declaration conflicts with target of using declaration already in scope" */
namespace P { extern int a; void f(); }
namespace X {
using P::a;
using P::f;
extern int a;
int f;
}
