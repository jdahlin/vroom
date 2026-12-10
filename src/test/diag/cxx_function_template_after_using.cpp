/* [namespace.udecl]/14: a function template of the same signature as
   one a using-declaration introduced into the namespace */
/* diag-differs: clang words it "declaration conflicts with target of using declaration already in scope" */
namespace P { template<typename> void ft(); }
namespace X {
using P::ft;
template<typename> void ft();
template<typename> void ft(int);
}
