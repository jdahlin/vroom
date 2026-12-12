// Microsoft x64 ABI: external names, overloads, namespaces and data.
void f() {}
void f(int) {}
int g(double) { return 0; }
namespace ns { int value; void f(int) {} }

// MSVC: ?f@@YAXXZ
// MSVC: ?f@@YAXH@Z
// MSVC: ?g@@YAHN@Z
// MSVC: ?f@ns@@YAXH@Z
// MSVC: ?value@ns@@3HA

namespace a { namespace a { void f() {} } }
namespace b { void b() {} }
// MSVC: ?f@a@1@YAXXZ
// MSVC: ?b@0@YAXXZ
