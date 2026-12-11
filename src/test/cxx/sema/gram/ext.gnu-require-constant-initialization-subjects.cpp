// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// clang's require_constant_initialization takes global variables alone,
// an error on any other subject.
#define ATTR __attribute__((require_constant_initialization)) // expected-note 0+ {{expanded from macro}}
void test_func_local(ATTR int param) { // expected-error {{only applies to global variables}}
  ATTR int x = 42; // expected-error {{only applies to}}
  ATTR extern int y;
}
struct ATTR class_mem { // expected-error {{only applies to}}
  int x;
};
ATTR int g = 1;
