// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] a name only a declaration with a syntax error may declare:
// its use is a follow-on of that error, which clang does not report.
unknown_t v; // expected-error {{unknown type name 'unknown_t'}}
int f() { return v; }
