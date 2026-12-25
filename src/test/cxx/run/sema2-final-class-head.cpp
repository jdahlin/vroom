/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.pre]/1: the class-virt-specifier after a simple-template-id is not
// the class's name; [temp.local]/1, [class.ctor], [class.dtor]: the
// injected-class-name in such a partial specialization
template <typename T, int L> class Holder;
template <typename T, int L> class Holder final {
public:
  int kind() const { return 1; }
};
template <typename T, int L> class Holder<T *, L> final {
  int *count;

public:
  explicit Holder(int *c) : count(c) {}
  ~Holder() noexcept { ++*count; }
  Holder *self() { return this; }
  int kind() const { return 2; }
};
template <typename T> class Holder<T, 7> final {
public:
  Holder() {}
  void destroy() { this->~Holder(); }
  int kind() const { return 3; }
};
template <typename T, int L> class Full {};
template <> class Full<int, 1> final {
public:
  int m;
  Full() : m(4) {}
  Full *self() { return this; }
};
template <typename T> struct Around {
  class In;
};
template <typename T> class Around<T>::In final {
public:
  int m;
  In() : m(5) {}
};
static_assert(__is_final(Full<int, 1>));
int main() {
  int destroyed = 0;
  {
    Holder<int *, 1> h(&destroyed);
    if (h.self() != &h || h.kind() != 2) return 1;
  }
  Holder<int, 7> s;
  s.destroy();
  Holder<int, 1> p;
  Full<int, 1> f;
  Around<int>::In in;
  if (f.self() != &f || f.m != 4 || in.m != 5) return 3;
  return destroyed == 1 && s.kind() == 3 && p.kind() == 1 ? 0 : 2;
}
