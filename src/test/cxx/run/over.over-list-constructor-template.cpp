// [over.over]/1, [over.match.list]: {1, &C::h} for a constructor template
// whose parameter const Fn & is not dependent: the overload set's target
// is Fn (libc++'s pair in clang's ContainerModeling.cpp).
struct C {
  int h(int) const { return 1; }
  int h(int, int) const { return 2; }
};
using Fn = int (C::*)(int) const;
struct P {
  int a;
  Fn f;
  template <class D = void> P(int a, const Fn &f) : a(a), f(f) {}
};
P q = {3, &C::h};
int main() {
  C c;
  return (c.*q.f)(0) + q.a == 4 ? 0 : 1;
}
