/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.def.default]/1: a function that is no special member function */
struct Z { virtual int constexpr f() = default; Z operator+(Z) = default; operator int() = default; int g() const = default; template <class T> void h() = default; };
void f() = default;
int operator+(Z, int) = default;
static int s() noexcept = default;
namespace N { struct Y { friend void k() = default; Y(int) = default; }; }
