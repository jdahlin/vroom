// RUN: %clang_cc1 -std=c++20 -fsyntax-only %s
// [over.match.viable]/3: a call whose only candidate's constraints the
// deduced arguments do not satisfy.
template <class T>
concept small = sizeof(T) < 2;
template <class T> void f(T) requires small<T> {}
void g() {
  f('a');
}
void h() {
  f(1.0); /*% error */
}
