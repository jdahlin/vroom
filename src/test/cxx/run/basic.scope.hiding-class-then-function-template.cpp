// [basic.scope.hiding]/2: a class name declared before the name of a function
// template of the same region: the function template hides it, so A(1) calls
// the template, and the elaborated-type-specifier still finds the class.
struct A { int v; };
template <class T> int A(T x) { return static_cast<int>(x) + 1; }

namespace N {
struct B { int v; };
template <class T> int B(T x) { return static_cast<int>(x) + 2; }
}

int main() {
  if (A(1) != 2) return 1;
  struct A a = {5};
  if (a.v != 5) return 2;
  if (N::B(1) != 3) return 3;
  struct N::B b = {6};
  if (b.v != 6) return 4;
  return 0;
}
