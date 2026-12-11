// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.over]/1: a function template's name without template arguments
// names a specialization only where a target type chooses one (CWG115).
template <typename T> int f(T); // expected-note {{candidate function template}}
void h() {
  (void)&f; // expected-error {{address of overloaded function 'f' cannot be cast to type 'void'}}
}
int (*p)(int) = &f;
int (*q)(int) = f;
void k(int (*)(int));
void j() { k(f); k(&f); }
