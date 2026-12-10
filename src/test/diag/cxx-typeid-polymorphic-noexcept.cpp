/* diag-flags: -x c++ -std=c++17 */
/* diag-differs: vcc cites [dcl.pre] */
namespace std { class type_info; }
struct B { virtual void f() {} };
struct D : B {} d;
static_assert(noexcept(typeid(d)), "");
static_assert(noexcept(typeid(*static_cast<D *>(nullptr))), "throws");
