/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.lookup.udir]/1: only namespace names, and [dcl.link]/6: a C
   variable defined in two namespaces */
struct A {
    struct B {};
};
using namespace A::B;
namespace Z = Missing;
void f()
{
    using namespace A;
}
namespace N {
extern "C" { int c; }
}
namespace M {
extern "C" { int c; }
}
