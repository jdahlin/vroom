// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [over.match.copy]/1.2 (CWG 5): a conversion function yielding a
// reference to the class or a class derived from it; the glvalue is then
// copied by the class's constructors, C(C&) here.
struct C { C(C &); };
struct D : C {};
struct E { operator D &(); } e;
const C c = e;
struct F { operator C &(); } f;
const C c2 = f;
