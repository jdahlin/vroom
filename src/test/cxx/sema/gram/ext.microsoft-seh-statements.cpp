// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_seh] __try with an __except or a __finally handler, and
// __leave, parse under -fms-extensions; off Windows clang rejects every
// __try ("not supported on this target"), and a __leave outside one.
void might_crash();
int f(int n, int d) {
  int r;
  __try { // expected-error {{SEH '__try' is not supported on this target}}
    r = n / d;
  } __except (_exception_code() == 0xC0000094) {
    r = 0;
  }
  return r;
}
void g() {
  __try { // expected-error {{SEH '__try' is not supported on this target}}
    might_crash();
    __leave;
  } __finally {
  }
}
void h() {
  __leave; // expected-error {{'__leave' statement not in __try block}}
}
int __except = 1;
int use() { return __except; }
