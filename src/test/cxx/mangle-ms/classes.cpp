struct A {}; class B {}; union U { int n; }; namespace ns { struct D {}; }
void a(A) {} void b(B) {} void u(U) {} void d(ns::D) {}
void p(A *) {} void r(const A &) {} void repeat(A,A) {}
A value; A make() { return {}; }
struct Mixed; class Mixed {}; void mixed(Mixed) {}
namespace ns { struct E {}; void f(E) {} E x; }
namespace ndup { struct ndup {}; void f(ndup) {} }
struct f {}; void f(struct f) {}

// MSVC: ?value@@3UA@@A
// MSVC: ?a@@YAXUA@@@Z
// MSVC: ?b@@YAXVB@@@Z
// MSVC: ?u@@YAXTU@@@Z
// MSVC: ?d@@YAXUD@ns@@@Z
// MSVC: ?p@@YAXPEAUA@@@Z
// MSVC: ?r@@YAXAEBUA@@@Z
// MSVC: ?repeat@@YAXUA@@0@Z
// MSVC: ?make@@YA?AUA@@XZ
// MSVC: ?mixed@@YAXVMixed@@@Z
// MSVC: ?f@ns@@YAXUE@1@@Z
// MSVC: ?x@ns@@3UE@1@A
// MSVC: ?f@ndup@@YAXU11@@Z
// MSVC: ?f@@YAXU0@@Z
