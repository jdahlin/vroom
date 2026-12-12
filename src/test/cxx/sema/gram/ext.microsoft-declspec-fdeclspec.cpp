// RUN: %clang_cc1 -std=c++14 -fdeclspec -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:microsoft_declspec] -fdeclspec: __declspec without -fms-extensions.
struct S {
  __declspec(nothrow) void f();
};
void g() { S().f(); }
