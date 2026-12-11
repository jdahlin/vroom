// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [class.friend]/11: a friend's unqualified template-id is not looked up in
// the class: the member template of its name is passed over.
namespace M {
template <class T> void i(T);
struct A {
  template <class T> void i(T);
  friend void i<>(int);
private:
  static void z();
};
template <> void i(int) { A::z(); }
}
