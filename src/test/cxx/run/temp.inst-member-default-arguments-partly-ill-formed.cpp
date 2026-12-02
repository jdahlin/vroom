/* [temp.inst]/3, [dcl.fct.default]: a member of a class template's
   specialization whose first default argument (Hash()) is ill-formed for
   the arguments, called with that argument given: the later default
   (Eq()) is used, the ill-formed one never needed (libc++'s
   unordered_map(n, hf) with a hasher that has no default constructor, V8's
   d8.cc) */
struct H { int s; explicit H(int s) : s(s) {} };
struct E { int e = 7; };
template <class Hash, class Eq> struct Map {
  int n, s, e;
  explicit Map(int n, const Hash &h = Hash(), const Eq &q = Eq()) : n(n), s(h.s), e(q.e) {}
  int get(int a, const Hash &h = Hash(), int b = 3) const { return a + h.s + b; }
};
struct M {
  Map<H, E> m;
  explicit M(int s) : m(10, H(s)) {}
};
int main() {
  M x(2);
  if (x.m.n != 10 || x.m.s != 2 || x.m.e != 7) return 1;
  if (x.m.get(1, H(4)) != 8) return 2;
  return 0;
}
