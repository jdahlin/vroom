/* diag-vxx-flags: -std=c++20 */
/* [module.interface]/6: "An exported redeclaration of a non-exported
   declaration of an entity is ill-formed", of internal linkage or of the
   module's */
export module M;
static int f();
export int f();
struct S;
export struct S;
namespace
{
namespace N
{
extern int x;
}
}
export int N::x;
int g();
int g();
export int h();
int h();
