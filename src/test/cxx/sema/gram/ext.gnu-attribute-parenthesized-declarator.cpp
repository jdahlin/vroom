// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:gnu_attributes] ( gnu-attribute-specifier-seq ptr-declarator ): the
// attributes are the declarator's (PR48540).
int (__attribute__((vector_size(16))) a);
typedef char vector[sizeof(a) == 16 ? 1 : -1];
int (__attribute__((unused)) *p);
typedef char pointer[sizeof(p) == sizeof(void *) ? 1 : -1];

template <typename T, int I> struct S {
  T (__attribute__((vector_size(16))) a);
  int (__attribute__((vector_size(I))) b);
  T (__attribute__((vector_size(I))) c);
};
void use() { S<int, 16> s; (void)s; }
