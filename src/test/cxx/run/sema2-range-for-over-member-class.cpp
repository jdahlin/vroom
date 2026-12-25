/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/9, [stmt.ranged]/1: a range whose iterator is a class of the
   current instantiation compares with its friend operator!= as instantiated */
template <class T> struct It { T *p; friend bool operator==(const It &a, const It &b) { return a.p == b.p; } };
template <class T> struct D {
  using iterator = It<T>;
  struct Range {
    iterator b, e;
    Range begin() const { return *this; }
    Range end() const { return Range{e, e}; }
    T &operator*() const { return *b.p; }
    Range &operator++() { ++b.p; return *this; }
    friend bool operator==(Range const &x, Range const &y) { return x.b == y.b; }
    friend bool operator!=(Range const &x, Range const &y) { return !(x == y); }
  };
  iterator end() { return iterator{nullptr}; }
  int go(iterator i, iterator j);
  template <class U> int tgo(iterator i, iterator j, U);
};
template <class T> int D<T>::go(iterator i, iterator j) { int n = 0; for (T &v : Range{i, j}) n += v; return n; }
template <class T> template <class U> int D<T>::tgo(iterator i, iterator j, U) { int n = 0; for (T &v : Range{i, j}) n += v; return n; }
int main()
{
    int a[3]{1, 2, 3};
    D<int> d;
    return d.go({a}, {a + 3}) + d.tgo({a}, {a + 2}, 1) - 9;
}
