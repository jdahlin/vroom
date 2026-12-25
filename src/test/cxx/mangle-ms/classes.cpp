struct A {}; class B {}; union U { int n; }; namespace ns { struct D {}; }
void a(A) {} void b(B) {} void u(U) {} void d(ns::D) {}
void p(A *) {} void r(const A &) {} void repeat(A,A) {}
A value; A make() { return {}; }
struct Mixed; class Mixed {}; void mixed(Mixed) {}
namespace ns { struct E {}; void f(E) {} E x; }
namespace ndup { struct ndup {}; void f(ndup) {} }
struct f {}; void f(struct f) {}

// MANGLE: ?value@@3UA@@A
// MANGLE: ?a@@YAXUA@@@Z
// MANGLE: ?b@@YAXVB@@@Z
// MANGLE: ?u@@YAXTU@@@Z
// MANGLE: ?d@@YAXUD@ns@@@Z
// MANGLE: ?p@@YAXPEAUA@@@Z
// MANGLE: ?r@@YAXAEBUA@@@Z
// MANGLE: ?repeat@@YAXUA@@0@Z
// MANGLE: ?make@@YA?AUA@@XZ
// MANGLE: ?mixed@@YAXVMixed@@@Z
// MANGLE: ?f@ns@@YAXUE@1@@Z
// MANGLE: ?x@ns@@3UE@1@A
// MANGLE: ?f@ndup@@YAXU11@@Z
// MANGLE: ?f@@YAXU0@@Z
