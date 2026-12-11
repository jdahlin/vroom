// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.unary.op]/3 (CWG589): the operand of & shall be an lvalue; clang's
// -Waddress-of-temporary is an error by default.
struct B {};
struct D : B {};
D f();
extern const B &b;
bool a;
const B *p = &(a ? f() : b); // expected-error {{taking the address of a temporary object of type 'const B'}}
const B *q = &b;
