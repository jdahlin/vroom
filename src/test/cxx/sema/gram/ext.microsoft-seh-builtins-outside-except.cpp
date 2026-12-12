// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_seh]: _exception_code() and _exception_info() belong to
// an __except's filter or block; named without a call they are builtins
// that must be called directly (exceptions-seh.cpp: as a template argument).
void f() {
  __exception_code(); // expected-error {{'__exception_code' only allowed in __except block or filter expression}}
}
void g() {
  (void)_exception_info; // expected-error {{builtin functions must be directly called}}
}
