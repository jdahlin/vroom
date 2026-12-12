// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] ([impl.clang]): the address of a property named
// by a qualified-id is an error, as of one named by a member access.
struct MSPropertyClass {
  int get() { return 42; }
  int __declspec(property(get = get)) n;
};
int MSPropertyClass::*g() {
  return &MSPropertyClass::n; // expected-error {{address of property expression requested}}
}
int (MSPropertyClass::*h())() { return &MSPropertyClass::get; }
