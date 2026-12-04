// [expr.prim.lambda.capture]/7: a local of a member function of a local
// class defined in a [=] lambda's body is declared inside that body: an
// inner [&] lambda captures it by reference, and the outer lambda does not
// capture it, so it is no const copy (LLVM's Caching.cpp assigns to an
// ErrorOr that way).
template <class T> struct Holder {
  T value;
  Holder() : value() {}
  template <class U> Holder(U &&v) : value(static_cast<U &&>(v)) {}
  Holder(Holder &&o) : value(o.value) {}
  Holder &operator=(const Holder &) { return *this; }
  Holder &operator=(Holder &&o) {
    value = o.value;
    return *this;
  }
};

int outer_value = 40;

int run() {
  auto outer = [=]() {
    struct Committer {
      int base;
      int commit() {
        Holder<int> h;
        int count = 0;
        auto store = [&]() {
          int x = base;
          h = static_cast<int &&>(x);
          count = count + 1;
        };
        store();
        store();
        return h.value + count;
      }
    };
    Committer c;
    c.base = outer_value;
    return c.commit();
  };
  return outer();
}

int main() {
  if (run() != 42)
    return 1;
  return 0;
}
