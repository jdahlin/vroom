// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [namespace.udecl]/9: a using-declaration in a block may name what the
// block's own declaration already declares; a block's function
// declaration is a function of the enclosing namespace (/14 does not
// forbid it), one of another namespace with the same parameters is.
void i(int);
extern int v;
namespace N { void j(int); } // expected-note {{target of using declaration}}
void a() { void i(int); using ::i; }
void b() { extern int v; using ::v; }
void c() { using N::j; void j(int); } // expected-error {{declaration conflicts with target of using declaration already in scope}} expected-note {{using declaration}}
