/* [basic.scope.declarative]/4: a variable template and a variable of
   one name in one scope */
/* diag-flags: -std=c++14 */
/* diag-differs: clang words it "redefinition of 'v' as different kind of symbol" */
namespace a { int v; template<typename T> T v; }
namespace b { template<typename T> T v; int v; }
namespace c { template<typename T> T var = T(); extern int var; }
