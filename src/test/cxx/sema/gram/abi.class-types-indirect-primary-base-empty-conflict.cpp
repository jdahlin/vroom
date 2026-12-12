// RUN: %clang_cc1 -std=c++98 -Wno-inaccessible-base -fsyntax-only -verify %s
// expected-no-diagnostics
// [abi:class-types] I, III: F, nearly empty with virtual bases of its own,
// is G's primary virtual base.  C is placed with its primary base B (an
// indirect primary base), whose empty A subobject would share offset 8
// with the virtual A placed before: C and B go to 16 ([impl.clang]
// BaseSubobjectInfo's PrimaryVirtualBaseInfo).
#define SA(n, p) int a##n[(p) ? 1 : -1]
struct A { };
struct B : A { virtual void b(); };
struct C : virtual B { };
struct D : virtual A { };
struct E : virtual B, D { };
struct F : E, virtual C { };
struct G : virtual F, A { };
struct H { G g; };
SA(0, sizeof(G) == 24);
SA(1, sizeof(H) == 24);
SA(2, sizeof(F) == 16);
