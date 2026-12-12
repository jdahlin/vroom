// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.type]/4: pointers to unrelated classes have no composite pointer
// type: comparing them, or choosing between them, is ill-formed; so is a
// built-in candidate's comparison of the conversion functions' results.
struct Base {};
struct Derived1 : Base {};
struct Derived2 : Base {};
template <typename T> struct ConvertibleToPtrOf {
  operator T *();
};
bool t1(ConvertibleToPtrOf<Derived1> d1, ConvertibleToPtrOf<Derived2> d2) {
  return d1 == d2; // expected-error {{invalid operands to binary expression}}
}
bool t2(Derived1 *a, Derived2 *b) { return a == b; } // expected-error {{comparison of distinct pointer types}}
Base *t3(bool c, Derived1 *a, Derived2 *b) { return c ? a : b; } // expected-error {{incompatible operand types}}
bool t4(Derived1 *a, Base *b) { return a == b; }
struct I1;
struct I2;
bool t5(I1 *a, I2 *b) { return a == b; } // expected-error {{comparison of distinct pointer types}}
