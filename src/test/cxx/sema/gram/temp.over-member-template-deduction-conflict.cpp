// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.over]/1: a member function template whose deduction from the call
// fails (T deduced as int and as long) gives no candidate; with no other
// one the call is ill-formed ([over.match]/3).
struct X {
  template <typename T> const T &min(const T &, const T &); // expected-note {{candidate template ignored: deduced conflicting types for parameter 'T' ('int' vs. 'long')}}
  template <typename T> void two(T *, T); // expected-note {{candidate template ignored: deduced conflicting types for parameter 'T' ('int' vs. 'char')}}
  template <typename T> void two(T, T, T); // expected-note {{candidate function template not viable: requires 3 arguments, but 2 were provided}}
};
void test_X_min(X x, int *p) {
  (void)x.min(1, 2l); // expected-error {{no matching member function for call to 'min'}}
  (void)x.min(1, 2);
  x.two(p, 'c'); // expected-error {{no matching member function for call to 'two'}}
}
