// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [namespace.qual]/2, [namespace.udir]/6: a qualified name's lookup that
// finds functions in several namespaces the using-directives nominate
// finds one overload set, for a call and for a using-declaration.
namespace Ints {
void f(int);
}
namespace Floats {
void f(float);
}
namespace Numbers {
using namespace Ints;
using namespace Floats;
struct Number {
  explicit Number(double);
};
}
namespace Numbers2 {
using Numbers::f;
}
void test(int i, float x, double d, Numbers::Number n) {
  Numbers::f(i);
  Numbers::f(x);
  Numbers2::f(i);
  Numbers2::f(x);
  Numbers::f(d); // expected-error {{call to 'f' is ambiguous}}
  // expected-note@6 {{candidate function}}
  // expected-note@9 {{candidate function}}
  Numbers2::f(n); // expected-error {{no matching function for call to 'f'}}
  // expected-note@6 {{candidate function not viable}}
  // expected-note@9 {{candidate function not viable}}
}
