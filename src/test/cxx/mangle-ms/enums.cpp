enum E { x }; enum class F : unsigned char { y }; enum class G : long long { z };
namespace n { enum class H : unsigned { q }; }
void a(E) {} void b(F) {} void c(G) {} void d(n::H) {}
E value; F get(){return F::y;} void p(E*) {} void r(const F&) {} void repeat(E,E) {}
enum class Forward : unsigned;
void forward(Forward*) {}
// MANGLE: ?forward@@YAXPEAW4Forward@@@Z
// MANGLE: ?value@@3W4E@@A
// MANGLE: ?a@@YAXW4E@@@Z
// MANGLE: ?b@@YAXW4F@@@Z
// MANGLE: ?c@@YAXW4G@@@Z
// MANGLE: ?d@@YAXW4H@n@@@Z
// MANGLE: ?get@@YA?AW4F@@XZ
// MANGLE: ?p@@YAXPEAW4E@@@Z
// MANGLE: ?r@@YAXAEBW4F@@@Z
// MANGLE: ?repeat@@YAXW4E@@0@Z
