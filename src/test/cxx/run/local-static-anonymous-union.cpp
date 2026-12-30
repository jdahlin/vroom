/* [class.union.anon], [stmt.dcl]/3: an anonymous union that is a static
   variable of a block: one object, whose members keep their values, numbered
   by its first named member beside the other variables of that name */
inline int count() { static union { int a; long b; }; return ++a; }
int two() { int r = 0; { static int bob = 5; r += bob++; } { static union { int bob; }; r += 10 * bob++; } { static int bob = 7; r += 100 * bob++; } { static union { int bob; }; r += 1000 * bob++; } return r; }
int g() { return 42; }
int init() { static union { int i = g(); char c; }; return i++; }
template <class T> int tmpl() { static union { int n; char m; }; return ++n; }
int nested() { static union { struct { int x, y; }; long z; }; x = 1; y += 2; return y; }
constexpr int cst() { union { int q = 3; }; return q; }
int main() {
  int r1 = count(), r2 = count();
  if (r1 != 1 || r2 != 2) return 1;
  int t1 = two(), t2 = two();
  if (t1 != 705 || t2 != 1816) return 2;
  int i1 = init(), i2 = init();
  if (i1 != 42 || i2 != 43) return 3;
  tmpl<int>(); tmpl<char>();
  if (tmpl<int>() != 2) return 4;
  nested();
  if (nested() != 4) return 6;
  static_assert(cst() == 3);
  return 0;
}
