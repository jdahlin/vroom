// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] an operator function declaration with a syntax error
// leaves the meaning of later operators on classes a follow-on of it.
struct S { int v; };
bool operator==(S a, S b) { return a.v == b.v; }
int operator-(int x,, int y); // expected-error {{expected parameter declarator}} expected-error {{overloaded 'operator-' must have at least one parameter of class or enumeration type}}
bool f(S a, S b) { return a == b; }
