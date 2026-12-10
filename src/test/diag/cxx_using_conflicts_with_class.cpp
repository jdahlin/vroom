/* [namespace.udecl]/12, [basic.scope.declarative]/4: a using-declaration
   naming a class or enumeration where another of the name is declared */
/* diag-differs: clang words it "target of using declaration conflicts with declaration already in scope" */
namespace P { struct s; enum e {}; }
namespace Y {
struct s;
enum e {};
using P::s;
using P::e;
}
