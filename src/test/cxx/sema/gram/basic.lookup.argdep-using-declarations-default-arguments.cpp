// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.argdep]/4 ([impl.clang]): argument-dependent lookup finds
// foo through two using-declarations, each naming it as declared at its
// point; clang keeps the more recent one, which saw z's default argument
// but not y's.
namespace ns0 { struct Foo {}; }
namespace A { void foo(ns0::Foo *p, int y, int z); }
namespace ns2 { using A::foo; }
namespace ns1 { struct Bar : ns0::Foo {}; }
namespace A { void foo(ns0::Foo *p, int y, int z = 0); } // expected-note {{candidate}}
namespace ns1 { using A::foo; }
namespace ns2 { struct Baz : ns1::Bar {}; }
namespace A { void foo(ns0::Foo *p, int y = 0, int z); }
void ok(ns2::Baz *p) { foo(p, 0); }
void bad(ns2::Baz *p) { foo(p); } // expected-error {{no matching function}}
// the function's own namespace associated: all it has
namespace B { struct S {}; void g(S, int = 1); }
namespace B { void g(S, int); }
void own(B::S s) { g(s); }
