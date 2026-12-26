// Microsoft x64 ABI: external names, overloads, namespaces and data.
void f() {}
void f(int) {}
int g(double) { return 0; }
namespace ns { int value; void f(int) {} }

// MANGLE: ?f@@YAXXZ
// MANGLE: ?f@@YAXH@Z
// MANGLE: ?g@@YAHN@Z
// MANGLE: ?f@ns@@YAXH@Z
// MANGLE: ?value@ns@@3HA

namespace a { namespace a { void f() {} } }
namespace b { void b() {} }
// MANGLE: ?f@a@1@YAXXZ
// MANGLE: ?b@0@YAXXZ
