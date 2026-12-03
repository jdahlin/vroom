// [class.mfct]/2, [class.static.data]/3, [temp.mem.func]/1: members of a class
// template declared in a namespace, defined in an enclosing namespace scope (the
// global one, the class template found by a using-directive: llvm's
// SmallVectorBase<Size_T>::mallocForGrow in lib/Support/SmallVector.cpp).
namespace ns {
template <class T> struct Base {
  int cap;
  void *grow(int n);
  static int count;
  struct Nested { int f(); };
};
}
using namespace ns;
template <class T> void *Base<T>::grow(int n) { cap = n; return this; }
template <class T> int Base<T>::count = 5;
template <class T> int Base<T>::Nested::f() { return 2; }
int main() {
  Base<int> b;
  Base<int>::Nested nn;
  return b.grow(3) == &b && b.cap == 3 && Base<int>::count == 5 && nn.f() == 2 ? 0 : 1;
}
