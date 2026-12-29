//% flags -std=c++20
struct Agg { int a; }; struct [[nodiscard]] NA { int a; }; struct N { N(int); operator int(); }; struct W { ~W(); }; struct __attribute__((warn_unused)) U { U(); ~U(); };
#define ID(x) x
#define F f()
#define G g(); 1
[[nodiscard]] int f(); int g();
template <class T> void t() { int i = 0;
  i;
  f();
  1;
  i == 1;
}
template void t<int>();
void z(int i, int *p, N n, Agg a) {
  Agg{1};
  Agg{};
  NA{1};
  NA{};
  int();
  int(1);
  int{1};
  (double)f();
  (Agg)a;
  N(1);
  (N)1;
  N{1};
  W();
  U();



  *p++;
  p[1];
  ID(i);
  ID(f());
  F;
  G;
  i ? 1 : 2;
  i ?: 2;
  i, 0;
  g(), 0;
  static_cast<int &&>(i);
  static_cast<Agg &&>(a);
  (int)g();
  (long)g();
  (int)f();
  if (i) i;
  if (i) ; else 1;
  while (i) 1;
  for (i; i; i);
  for (f(); i; 1);
  switch (i) { case 1: 1; }
  l: 1;
  return;
  1;
}
int k(decltype(f(), 1) q) { return sizeof(({ f(); 1; })); }
constexpr int kk(int x) { x; return 1; }
auto ll = [](int x) { x; f(); };
__attribute__((warn_unused_result)) int k1();
int h2() __attribute__((warn_unused_result));
[[clang::warn_unused_result]] int h3();
[[gnu::warn_unused_result]] int h4();
int h5 [[nodiscard]] ();
template <class X> [[nodiscard]] X t1(X);
struct S { template <class X> [[nodiscard]] X m(X); template <class X> __attribute__((warn_unused_result)) X n(X); [[nodiscard]] friend int fr(S) { return 1; } static __attribute__((pure)) int p(); };
template <class T> struct Q { [[nodiscard]] int a(); template <class X> [[nodiscard]] X m(X); __attribute__((warn_unused_result)) int b(); [[nodiscard]] Q(int); };
template <class T> struct [[nodiscard]] QQ { }; template <class T> QQ<T> mk(T); template <class T> QQ(T) -> QQ<T>;
void attributes(S s, Q<int> q) {
  k1();
  h2();
  h3();
  h4();
  h5();
  t1(1);
  s.m(1);
  s.n(1);
  fr(s);
  s.p();
  q.a();
  q.m(1);
  q.b();
  Q<int>(1);
  mk(1);
}
