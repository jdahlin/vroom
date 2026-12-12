// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [over.match.copy]/1.2: copy-initializing a class from another class
// considers the conversion functions that yield it; one whose
// ref-qualifier the source's value category does not bind is not
// viable ([over.match.funcs]/5), and with no other the initialization
// is ill-formed.
struct Target {}; // expected-note 4 {{candidate constructor}}
struct MoveOnly {
  MoveOnly(MoveOnly &&);
  operator Target() &&; // expected-note {{candidate function not viable: expects an rvalue for object argument}}
};
struct Other {};
struct ToOther {
  operator Other() &; // expected-note {{candidate function}}
};
extern MoveOnly moveonly;
Target t1() { return static_cast<MoveOnly &&>(moveonly); }
Target t2() {
  MoveOnly &r = moveonly;
  return r; // expected-error {{no viable conversion from returned value of type 'MoveOnly' to function return type 'Target'}}
}
Target t3(ToOther &o) {
  return o; // expected-error {{no viable conversion from returned value of type 'ToOther' to function return type 'Target'}}
}
