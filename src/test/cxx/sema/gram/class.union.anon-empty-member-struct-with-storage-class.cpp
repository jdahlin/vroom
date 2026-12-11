// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// clang's unnamed member struct with no members and a storage class or
// cv-qualifier declares nothing: dropped with a warning.
struct E {
  static struct { // expected-warning {{declaration does not declare anything}}
  };
  const struct { // expected-warning {{declaration does not declare anything}}
  };
  int i;
};
int n = sizeof(E);
