// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.conv.fct]/1: the name operator T finds the conversion functions
// to T alone: with none to T it names nothing, whatever else converts to
// T; with one, it is that one, whatever else would convert better.  A
// conversion function is a member, so an ill-formed declaration of one
// declares no operator function for other classes' operands.
class X {
public:
  operator bool();
  operator int() const;
  bool f() { return operator bool(); }
  int h() { return operator int(); }
  float g() { return operator float(); } // expected-error {{use of undeclared 'operator float'}}
};
operator int(); // expected-error {{conversion function must be a non-static member function}}
struct Y {};
struct Z {
  operator const Y *() const;
};
void test() {
  Z z;
  (void)(z != 0);
}
