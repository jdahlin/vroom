// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// CWG165, as clang does it: a class that only a friend declaration names in
// N is defined by struct N::B {} and can be used after it.
namespace N {
struct A { friend struct B; };
}
struct N::B { int x; };
N::B b;
int i = b.x;
