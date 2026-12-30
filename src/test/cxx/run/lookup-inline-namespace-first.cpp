/* [namespace.qual]/2: a namespace's inline namespaces are searched before the
   namespaces its using-directives nominate, also through another
   using-directive (GCC's inline-ns3.C); [dcl.link]/7: a variable with C
   language linkage declared again beside its using-declaration (linkage2.C) */
// std: c++20
namespace C {
int f()
{
    return 1;
}
}
namespace B {
using namespace C;
inline namespace B1 {
int f()
{
    return 2;
}
}
}
namespace A {
using namespace B;
}

namespace x {
extern "C" const int shared_constant;
}
using x::shared_constant;
extern "C" int const shared_constant = 7;

int main()
{
    if (A::f() != 2 || B::f() != 2)
        return 1;
    if (x::shared_constant != 7 || &x::shared_constant != &::shared_constant)
        return 2;
    return 0;
}
