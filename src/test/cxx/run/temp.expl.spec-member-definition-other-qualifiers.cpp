// [temp.expl.spec]/7, [class.mfct]/1: an out-of-class member of an explicit
// specialization written with other qualifiers for its argument
// (GraphTraits<G *> under using-directives for GraphTraits<clang::ento::G *>,
// clang's ExplodedGraph.cpp): the declarator's later names are its members.
namespace llvm { template <class T> struct GraphTraits; }
namespace clang { namespace ento { struct G { int n; }; } }
namespace llvm {
template <> struct GraphTraits<clang::ento::G *> {
  using GraphTy = clang::ento::G *;
  using nodes_iterator = int;
  static nodes_iterator nodes_begin(const GraphTy g);
};
}
using namespace clang;
using namespace ento;
llvm::GraphTraits<G *>::nodes_iterator
llvm::GraphTraits<G *>::nodes_begin(const GraphTy g) { return g->n; }
int main() { G g{5}; return llvm::GraphTraits<G *>::nodes_begin(&g) == 5 ? 0 : 1; }
