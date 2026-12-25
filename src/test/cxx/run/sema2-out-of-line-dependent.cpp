/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.mem.func]/1, [temp.over.link]/5: a member defined outside its class
// template whose parameters' types have dependent expressions, written again
// there: a non-type argument, an array bound, a decltype
template <int L> class Weak;
template <int L> struct Count {
  int m;
  Count(const Weak<L> &r);
  Count(const Weak<L> &r, int extra) noexcept;
  explicit Count(int (&a)[L]);
  void take(int (&a)[L + 1]);
  void take(int (&a)[L + 2]);
  int of(Weak<L> r) const;
};
template <int L> class Weak { public: int v; };
template <int L> Count<L>::Count(const Weak<L> &r) : m(r.v) {}
template <int L> inline Count<L>::Count(const Weak<L> &r, int extra) noexcept : m(r.v + extra) {}
template <int L> Count<L>::Count(int (&a)[L]) : m(a[0]) {}
template <int L> void Count<L>::take(int (&a)[L + 2]) { m += a[L + 1]; }
template <int L> void Count<L>::take(int (&a)[L + 1]) { m += a[L]; }
template <int L> int Count<L>::of(Weak<L> r) const { return m + r.v; }

template <typename T> struct Next {
  int f(decltype(T() + 1) a);
};
template <typename T> int Next<T>::f(decltype(T() + 1) a) { return a; }

int main() {
  Weak<1> w;
  w.v = 3;
  Count<1> a(w), b(w, 2);
  if (a.m != 3 || b.m != 5) return 1;
  int one[1] = {7}, two[2] = {0, 20}, three[3] = {0, 0, 300};
  Count<1> c(one);
  c.take(two);
  c.take(three);
  if (c.m != 327 || c.of(w) != 330) return 2;
  Next<int> n;
  if (n.f(4) != 4) return 3;
  return 0;
}
