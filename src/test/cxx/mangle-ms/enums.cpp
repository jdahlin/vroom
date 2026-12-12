enum E { x }; enum class F : unsigned char { y }; enum class G : long long { z };
namespace n { enum class H : unsigned { q }; }
void a(E) {} void b(F) {} void c(G) {} void d(n::H) {}
E value; F get(){return F::y;} void p(E*) {} void r(const F&) {} void repeat(E,E) {}
enum class Forward : unsigned;
void forward(Forward*) {}
// MSVC: ?forward@@YAXPEAW4Forward@@@Z
// MSVC: ?value@@3W4E@@A
// MSVC: ?a@@YAXW4E@@@Z
// MSVC: ?b@@YAXW4F@@@Z
// MSVC: ?c@@YAXW4G@@@Z
// MSVC: ?d@@YAXW4H@n@@@Z
// MSVC: ?get@@YA?AW4F@@XZ
// MSVC: ?p@@YAXPEAW4E@@@Z
// MSVC: ?r@@YAXAEBW4F@@@Z
// MSVC: ?repeat@@YAXW4E@@0@Z
