// [over.ics.ref], [dcl.init.ref]/5.4: an object whose class has operator
// T() and a template operator Source<U>() (which yields only classes)
// bound to const D *const & between two overloads (clang's
// ExternalASTMerger.cpp Source<DeclContext *> in std::map::find).
struct D {};
template <typename T> struct Source {
  T t;
  Source(T t) : t(t) {}
  operator T() { return t; }
  template <typename U> operator Source<U>() { return Source<U>(t); }
};
struct M {
  const D *key;
  int find(const D *const &k) { return k == key ? 1 : 3; }
  int find(const D *const &k) const { return 2; }
};
int main() {
  D d;
  M m{&d};
  Source<D *> s(&d);
  return m.find(s) == 1 ? 0 : 1;
}
