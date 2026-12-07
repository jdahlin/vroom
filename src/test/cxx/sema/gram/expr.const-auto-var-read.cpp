// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
extern char huge[0x20000000];
static_assert(&huge[0x10000000] - &huge[0] == 0x10000000, "");
