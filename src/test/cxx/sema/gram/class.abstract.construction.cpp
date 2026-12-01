// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [class.abstract]: no object of an abstract class is created except as a
// base class subobject.
struct shape {
  virtual void draw() = 0;
};
struct square : shape {
  void draw() override {}
};
void f() {
  square s;
}
void g() {
  shape s;
}
void h() {
  new shape;
}
