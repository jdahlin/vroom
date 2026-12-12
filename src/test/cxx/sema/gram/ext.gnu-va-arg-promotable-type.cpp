// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_va_arg] va_arg of a type the default argument promotions
// change has undefined behavior, which clang warns about: the expression
// is well-formed, of the type-id's type.
void promotable(int a, ...) {
  __builtin_va_list ap;
  __builtin_va_start(ap, a);
  char c = __builtin_va_arg(ap, char); // expected-warning {{second argument to 'va_arg' is of promotable type 'char'; this va_arg has undefined behavior because arguments will be promoted to 'int'}}
  float f = __builtin_va_arg(ap, float); // expected-warning {{second argument to 'va_arg' is of promotable type 'float'; this va_arg has undefined behavior because arguments will be promoted to 'double'}}
  enum Small { One };
  Small s = __builtin_va_arg(ap, Small);
  bool b = __builtin_va_arg(ap, bool); // expected-warning {{promotable type 'bool'}}
  __builtin_va_end(ap);
}
void prvalue(int a, ...) {
  __builtin_va_list ap;
  short *p = &__builtin_va_arg(ap, short); // expected-warning {{promotable type 'short'}} expected-error {{cannot take the address of an rvalue of type 'short'}}
}
