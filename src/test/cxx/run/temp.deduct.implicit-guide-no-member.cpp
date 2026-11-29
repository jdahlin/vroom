// [temp.deduct]/8, [over.match.class.deduct]/1: an implicit deduction guide
// whose parameter type typename A::missing fails to substitute is dropped,
// before the class is instantiated for it; the other guide is chosen
struct E {};
struct F {
  using missing = long;
};
template <class A = E> struct W {
  W(typename A::missing) {}
  int v = 3;
};
W(int) -> W<F>;

int main() {
  W w(1);
  return w.v - 3;
}
