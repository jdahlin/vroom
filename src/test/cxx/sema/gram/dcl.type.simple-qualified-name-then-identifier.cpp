// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A qualified name and then an identifier at a declaration's start is a
// type-name and a declarator: no expression or declarator-id is two names
// in a row.  The parser cannot look through a typedef-name of a class in
// the nested-name-specifier; analysis does.
namespace N {
  struct W { typedef int t; };
  typedef W foo;
}
using namespace N;
foo::t y;
int z = y;
foo::bar x; // expected-error {{no type named 'bar' in 'N::W'}}
