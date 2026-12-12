// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.new]/6: new C() of an array type-id C allocates the array, each
// element value-initialized; [ext:gnu_attributes] an unavailable member
// (operator new[] too) is ill-formed to use.
struct N {
  N();
};
template <class C> void *object_creator() { return new C(); }
template void *object_creator<N[4]>();
typedef int Ints[5];
int *ints() { return new Ints(); }

struct New3 {
  New3();
  void *operator new[](__SIZE_TYPE__) __attribute__((unavailable)); // expected-note 2 {{explicitly marked unavailable here}}
  void f() __attribute__((unavailable)); // expected-note {{explicitly marked unavailable here}}
};
template <class C> void *unavailable_creator() {
  return new C(); // expected-error {{'operator new[]' is unavailable}}
}
template void *unavailable_creator<New3[4]>(); // expected-note {{instantiation}}
New3 *many() { return new New3[2]; } // expected-error {{'operator new[]' is unavailable}}
void call(New3 n) { n.f(); } // expected-error {{'f' is unavailable}}
