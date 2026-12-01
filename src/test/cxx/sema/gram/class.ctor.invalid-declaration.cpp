// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [class.ctor], [class.dtor]: a declaration without decl-specifiers that is
// no special member; no access declaration since C++11.
struct A {
  *A();
};
struct B {
  &~B();
};
struct base {
  int x;
};
struct C : base {
  base::x;
};
struct D {
  D();
  ~D();
};
