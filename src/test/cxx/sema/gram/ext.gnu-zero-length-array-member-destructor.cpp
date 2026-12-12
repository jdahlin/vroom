// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_zero_length_array]: a zero-length array member has no element
// to construct, copy or destroy, so constructors and destructors invoke
// none of its element's functions (before C++11 not even the implicit
// ones'), while the implicit copy assignment still calls the element's.
class Foo {
  ~Foo();
  Foo(const Foo &);
  Foo &operator=(const Foo &); // expected-note {{implicitly declared private here}}
public:
  Foo(int);
  Foo();
};
class Bar {
  int foo_count;
  Foo foos[0];
  Foo foos2[0][2];
  Foo foos3[2][0];
public:
  Bar() : foo_count(0) {}
  ~Bar() {}
};
void testBar() {
  Bar b;
  Bar b2(b);
}
struct A { // expected-error {{'operator=' is a private member of 'Foo'}}
  int n;
  Foo f[0];
};
void use(A *p, A *q) {
  A x;
  A y(x);
  *p = *q; // expected-note {{in implicit copy assignment operator for 'A' first required here}}
}
