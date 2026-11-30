// [dcl.init]/17, [ext:clang_atomic]: a member of type _Atomic(T), T a class,
// initialized from a T in a mem-initializer, as libc++'s
// __cxx_atomic_base_impl<T>(T) does
struct P { int a; int b; };

template <class T> struct Base {
  Base() = default;
  explicit Base(T v) : value(v) {}
  _Atomic(T) value;
  T load() { return __c11_atomic_load(&value, 5); }
};

int main() {
  Base<P> p(P{1, 2});
  P v = p.load();
  if (v.a != 1 || v.b != 2)
    return 1;
  Base<int> i(3);
  return i.load() - 3;
}
