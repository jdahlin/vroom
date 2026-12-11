// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-extra-qualification %s
// expected-no-diagnostics
// [class.pre]: a qualified class definition naming a class that a
// using-declaration binds in the namespace defines the class it names.
namespace N {
struct D;
}
namespace M {
using N::D;
}
struct M::D {
  int x;
};
int a = sizeof(N::D);
