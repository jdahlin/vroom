// [ext:clang_atomic] _Atomic(T) of a trivially copyable class T of 8 bytes,
// as libc++'s std::atomic<T> declares it: its address taken through a
// reference, and the __c11_atomic builtins that move the value
struct S { int a; short b, c; };

template <class T> struct Atomic {
  _Atomic(T) value;
  T load() { return __c11_atomic_load(__builtin_addressof(value), 5); }
  void store(T v) { __c11_atomic_store(&value, v, 5); }
  T exchange(T v) { return __c11_atomic_exchange(&value, v, 5); }
  bool compare_exchange(T &e, T v) {
    return __c11_atomic_compare_exchange_strong(&value, &e, v, 5, 5);
  }
};

Atomic<S> x;

int main() {
  __c11_atomic_init(&x.value, S{1, 2, 3});
  S v = x.load();
  if (v.a != 1)
    return 1;
  x.store(S{v.a + 1, 2, 3});
  S o = x.exchange(S{7, 8, 9});
  if (o.a != 2)
    return 2;
  S e{7, 8, 9};
  if (!x.compare_exchange(e, S{10, 0, 0}))
    return 3;
  if (x.compare_exchange(e, S{11, 0, 0}) || e.a != 10)
    return 4;
  return x.load().a - 10;
}
