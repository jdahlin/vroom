// RUN: %clang_cc1 -std=c++17 -fdeclspec -fsyntax-only -verify %s
// [ext:gnu_attributes] an __attribute__ may start a parenthesized
// declarator; [ext:microsoft_declspec] a __declspec may not.
int (__attribute__((aligned(16))) a);
int (__declspec(align(16)) b); // expected-error {{expected unqualified-id}} expected-error {{expected ')'}} expected-note {{to match this '('}}
