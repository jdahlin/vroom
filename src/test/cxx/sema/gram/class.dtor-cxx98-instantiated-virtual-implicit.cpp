// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.dtor]: before C++11 nothing is deleted; an instantiated class's
// implicit virtual destructor that a base's private destructor makes
// ill-formed is an error only where it is first used (typeid of the
// polymorphic glvalue uses the virtual table).
namespace std { class type_info; }
class A { virtual ~A(); }; // expected-note {{implicitly declared private here}}
template <typename T> class B {
public:
  class Inner : public A {}; // expected-error {{base class 'A' has private destructor}}
  static Inner i;
  static const unsigned value = sizeof(i) == 4;
};
int f() { return B<int>::value; }
void t(B<float>::Inner bfi) {
  (void)typeid(bfi); // expected-note {{in implicit destructor for 'B<float>::Inner' first required here}}
}
