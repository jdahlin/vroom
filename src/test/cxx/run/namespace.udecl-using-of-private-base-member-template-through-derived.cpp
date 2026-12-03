struct Traits { void t() {} };
template <class T> struct Simple {
  template <class C> void sort(C c) { n = c(n); }
  int n = 1;
};
template <class T, class Tr> class Impl : public Tr, Simple<T> {
  using base_list_type = Simple<T>;
public:
  using base_list_type::sort;
  int get() { return this->n; }
};
template <class T> class Ilist : public Impl<T, Traits> {};
struct Holder {
  Ilist<int> m;
  template <class C> void sort(C c) { m.sort(c); }
};
int main() {
  Holder h;
  h.sort([](int x) { return x + 41; });
  return h.m.get() != 42;
}
