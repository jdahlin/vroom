// [expr.prim.id.qual], [class.copy.assign]/2: B::operator=(x) names the
// implicit (here defaulted, trivial) copy and move assignment operators
// beside B's operator= templates (LLVM's CommandLine.h opt_storage over
// std::optional).
struct tag {
  explicit tag(int) {}
};

struct B {
  int v = 0;
  B() = default;
  B &operator=(tag) { v = -1; return *this; }
  B &operator=(const B &) = default;
  B &operator=(B &&) = default;
  template <class U, class = typename U::nothing> B &operator=(U &&)
  {
    v = -2;
    return *this;
  }
};

template <class D> struct Storage : D {
  template <class T> void set(const T &x) { D::operator=(x); }
  void move(B &&x) { D::operator=(static_cast<B &&>(x)); }
};

int main()
{
    Storage<B> s;
    B source;
    source.v = 7;
    s.set(source);
    if (s.v != 7)
        return 1;
    B other;
    other.v = 9;
    s.move(static_cast<B &&>(other));
    if (s.v != 9)
        return 2;
    return 0;
}
