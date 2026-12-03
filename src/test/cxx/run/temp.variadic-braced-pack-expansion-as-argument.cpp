// [temp.variadic]/5, [dcl.init.list]/3: a braced-init-list argument whose
// elements are a pack expansion, for a parameter that is an aggregate of
// the pack's size (llvm::opt::ArgList::filtered).
template <class T, unsigned long N> struct Array {
  T items[N];
};

template <unsigned N> struct Iter {
  int first;
  int count;
  Array<int, N> ids;
  Iter(int first, int count, const Array<int, N> &ids)
      : first(first), count(count), ids(ids)
  {
  }
  int sum() const
  {
    int s = 0;
    for (unsigned i = 0; i < N; i++)
      s += ids.items[i];
    return s;
  }
};

inline int toId(int v) { return v * 2; }

template <class... Ids> int filtered(Ids... ids)
{
  using It = Iter<sizeof...(Ids)>;
  It a(0, 1, {toId(ids)...});
  It b(1, 2, {toId(ids)...});
  return a.sum() + b.sum() + a.first + b.count;
}

int main()
{
  if (filtered(1, 2, 3) != 12 + 12 + 0 + 2)
    return 1;
  if (filtered(5) != 10 + 10 + 0 + 2)
    return 2;
  return 0;
}
