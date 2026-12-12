// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_unaligned] __unaligned is a cv-qualifier: it tells overloads
// apart, is dropped implicitly (a warning), binds references, calls a const
// member function, and is no const; a second definition of a function is
// an error that leaves its other overloads alone.
void f(int *) {}
void f(__unaligned int *) {}
int g(int) { return 0; }
int g(__unaligned int) { return 1; } // expected-error {{redefinition of 'g'}} expected-note@-1 {{previous definition is here}}
int g(char *) { return 2; }
struct S {
  bool operator==(int) const;
  void m() __unaligned;
};
void use() {
  int *p1 = 0;
  f(p1);
  __unaligned int *p2 = 0;
  f(p2);
  int *b = p2; // expected-warning {{drops __unaligned qualifier}}
  void *y = p2;
  S __unaligned s;
  bool e = s == 42;
  S &r = s;
  const __unaligned int *c = 0;
  int *d = c; // expected-error {{cannot initialize a variable of type 'int *' with an lvalue of type 'const __unaligned int *'}}
  g((char *)0);
}
