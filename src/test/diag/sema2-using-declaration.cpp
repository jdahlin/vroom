/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [namespace.udecl], ill-formed using-declarations (clang's messages) */
namespace N { int f(int); struct S {}; int v; namespace I {} enum E { e1 }; }
struct C { int m; };
using N::nope;
using ::nope2;
using N::I;
using C::m;
int v;
using N::v;
using typename N::v;
namespace M { int g(int); }
int g(int);
using M::g;
namespace P { void h(int); }
namespace Q { using P::h; void h(int); }
