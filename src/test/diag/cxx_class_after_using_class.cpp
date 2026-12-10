/* [namespace.udecl]/12, [basic.scope.declarative]/4: a class declared or
   defined where a using-declaration named another class */
/* diag-differs: clang words it "declaration conflicts with target of using declaration already in scope" */
namespace X { class A; struct s; }
namespace Y {
using X::A;
using X::s;
class A {};
struct s;
}
