// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.ref]/1.1: a copy-initialization of a reference has only the
// non-explicit conversion functions as candidates; a direct-initialization
// has the explicit ones too.
struct ExplicitConvToRef {
  explicit operator int &(); // expected-note {{explicit}} expected-warning {{explicit conversion functions are a C++11 extension}}
};
void test(ExplicitConvToRef ecr) {
  int &i1 = ecr; // expected-error {{no viable conversion from 'ExplicitConvToRef' to 'int'}}
}
void ok(ExplicitConvToRef ecr) {
  int &i2(ecr);
}
