// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] a property is read through its get= function
// and assigned through its put= function: a use with no such accessor,
// or one the class does not declare, and its address are errors.
struct S {
  __declspec(property(get = GetV)) int V1;
  __declspec(property(put = SetV)) int V2;
  __declspec(property(get = GetV, put = SetNone)) int V3;
  int GetV() { return 123; }
  void SetV(int) {}
};
void read_without_getter(S s) {
  int i = s.V2; // expected-error {{no getter defined for property 'V2'}}
}
void write_without_setter(S s) {
  s.V1 = 12; // expected-error {{no setter defined for property 'V1'}}
}
void setter_not_declared(S s) {
  s.V3 = 14; // expected-error {{no member named 'SetNone' in 'S'}} expected-error {{cannot find suitable setter for property 'V3'}}
}
int *address(S &s) {
  return &s.V1; // expected-error {{address of property expression requested}}
}
