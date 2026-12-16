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
void arrays() {
  int a[2] = {1, 2}; // expected-note {{'a' declared here}}
  int (^first)(void) = ^{ return a[0]; }; // expected-error {{cannot refer to declaration with an array type inside block}}
}
int (^defaulted)(int) = ^(int x = "x") { return x; }; // expected-error {{cannot initialize a parameter of type 'int' with an lvalue of type 'const char[2]'}} expected-note {{passing argument to parameter 'x' here}}
// [dcl.fct.default] in a default argument at namespace scope
int in_default(int (^p)(void) = ^{ return 1; });
int in_later_default(int n, int (^p)(void) = ^{ return 1; });
