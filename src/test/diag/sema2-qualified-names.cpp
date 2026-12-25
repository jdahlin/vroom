/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [basic.lookup.qual] and [namespace.qual]/3 names a qualified
   lookup does not find, [dcl.meaning]/1 qualified declarator-ids of no
   earlier declaration, [namespace.memdef]/2 a definition outside an
   enclosing namespace, as clang diagnoses them */
namespace N { int v; int f(int); namespace J { extern int u; } }
namespace M { }
int a1 = N::nope;
int a4 = ::nope;
int N::q = 1;
int N::g() { return 0; }
namespace M { int N::v = 3; }
N::Q y;
typedef int T;
int a5 = T::v;
int N::f(int) { return 0; }
int a6 = N::J::nope();
