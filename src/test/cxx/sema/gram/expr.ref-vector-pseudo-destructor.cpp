// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:gnu_vector_size]: a vector has a pseudo-destructor.
typedef float f4 __attribute__((__vector_size__(16)));
void g(f4 *p) {
  p->~f4();
  (*p).~f4();
}
