// [temp.inst]/4, [class.mem]/6: when a deferred member class of a class
// template specialization is completed while its enclosing specialization is
// still being defined (e.g. via sizeof(Inner) in an enum or static_assert),
// its member function bodies must be postponed rather than analysed
// immediately, so they can reference members declared later in the enclosing
// specialization and unused member functions are not eagerly instantiated.

template <typename T>
struct Outer {
  struct Inner {
    int v;
    constexpr Inner(int x) : v(x * kFactor) {}
    int get() const { return v + kOffset; }
    // Unused member function: must not be instantiated when Inner is completed.
    int unused() const { return T::nonexistent_member(); }
  };

  enum { kInnerSize = sizeof(Inner) };
  static_assert(kInnerSize == sizeof(int));

  static constexpr int kFactor = 3;
  static constexpr int kOffset = 7;

  static int compute(int x) {
    Inner in(x);
    return in.get();
  }
};

int main() {
  if (Outer<int>::kInnerSize != sizeof(int)) return 1;
  if (Outer<int>::compute(10) != 37) return 2;
  return 0;
}
