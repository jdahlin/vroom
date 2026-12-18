// Boost.Cobalt detail/thread.hpp:102: a using-declaration of a base whose name has
// functions and member function templates, followed by another base's function.
struct A0 {};
struct B0 { int g(A0) { return 10; } template <class T> int g(T *) { return 1; } };
struct B1 { int g(long) { return 3; } };
struct D : B0, B1 {
  using B0::g;
  using B1::g;
};
int main() { D d; int x; return (d.g(A0{}) == 10 && d.g(&x) == 1 && d.g(2L) == 3) ? 0 : 1; }
