// [namespace.unnamed]/1: every unnamed-namespace-definition of a scope is
// the one namespace: a namespace nested in a second one is a reopening of
// the first's, and its class template is a template-name in a later use.
namespace {
namespace ns {
struct B {};
}
} // namespace
namespace {
namespace ns {
template <typename T> struct K {
  static int value() { return sizeof(T); }
};
} // namespace ns
} // namespace
template <typename N> int f(const N *) { return ns::K<N>::value(); }
int main() {
  int a = 0;
  if (f(&a) != sizeof(int))
    return 1;
  ns::B b;
  if (f(&b) != 1)
    return 2;
  return 0;
}
