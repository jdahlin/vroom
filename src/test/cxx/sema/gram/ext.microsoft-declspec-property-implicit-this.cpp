// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] a property named alone in a member function is
// this->property; its address is the address of what get= returns, an
// error when that is no lvalue.
struct Ref {
  __declspec(property(get = get, put = put)) int value;
  int stored;
  int &get() { return stored; }
  void put(int v) { stored = v; }
  int use() { value = 3; int *p = &value; int a = value; return a & value; }
};
struct Val {
  __declspec(property(get = get)) int value;
  int get() { return 0; }
  void take() { &value; } // expected-error {{address of property expression requested}}
};
