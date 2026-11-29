// [temp.inst]/2: a member class of a class template specialization is
// defined where a non-static data member requires it, also while the
// specialization's argument is being defined (CRTP: V8's ParserBase<Impl>
// holding its NextArrowFunctionInfo)
template <class Impl> struct Base {
  struct Info {
    int id = -1;
    int *scope = nullptr;
    bool Has() const { return scope == nullptr; }
    void Reset() { id = 4; }
  };
  Info info;
};
struct Derived : Base<Derived> {
  int more = 2;
};

int main() {
  Derived d;
  if (d.info.id != -1 || !d.info.Has())
    return 1;
  d.info.Reset();
  return d.info.id + d.more - 6;
}
