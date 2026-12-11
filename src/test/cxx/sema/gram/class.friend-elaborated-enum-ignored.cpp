// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// clang ignores friend enum E; of a declared enumeration, with a warning:
// it befriends nothing.
enum E {};
class A1 {
  friend enum E; // expected-warning {{elaborated enum specifier cannot be declared as a friend}} expected-note {{remove 'enum' to befriend an enum}}
  int i;
};
int n = sizeof(A1);
