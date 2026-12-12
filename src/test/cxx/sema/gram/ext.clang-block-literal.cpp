// RUN: %clang_cc1 -std=c++98 -fblocks -fsyntax-only -verify %s
// [ext:clang_blocks] block literals: ^ attributes_opt (parameters)_opt
// { body }, a block pointer to a function whose return type the body's
// return statements give; the enclosing function's variables are const
// copies in the body.
int (^b1)(int) = ^(int arg) { return arg; };
int (^b2)(int, const char *, ...) = ^ __attribute__((__format__(__printf__, 2, 3))) (int arg, const char *format, ...) { return 5; };
void (^b3)(void) = ^{ };
int f(int k) {
  int (^g)(int) = ^(int x) { return x + k; };
  return g(1) + b2(1, "x") + b1(2);
}
long (^bad)(int) = ^(int x) { return x; }; // expected-error {{cannot initialize a variable of type 'long (^)(int)' with an rvalue of type 'int (^)(int)'}}
void h() {
  int k = 0;
  void (^w)(void) = ^{ k = 1; }; // expected-error {{variable is not assignable (missing __block type specifier)}}
}
