/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* [class.bit]/1: a bit-field wider than its type: "the extra bits are
   padding bits" ([abi:class-types] 2.4: laid out as one of the largest
   integer type it holds), read, stored, copied, passed and folded (an
   error for Windows, as with clang) */
extern "C" int printf(const char *, ...);
extern "C" void *memset(void *, int, __SIZE_TYPE__);
struct A { int n : 1024; };
struct B { char c; int : 300; bool b : 16; bool d : 1; short s : 17; unsigned u : 3; long l : 90; int e; };
struct C1 { char c : 3; short s : 20; unsigned u : 7; volatile int v : 40; int w : 5; };
struct [[gnu::packed]] P { char c : 3; short s : 20; int t : 40; char d; };
union U { int n : 100; char c : 9; };
template <class T, int N> struct T1 { char c; T t : N; char d : 2; };
template <class T> struct T2 { T t : 40; char d : 2; };
#pragma pack(2)
struct K { char c; int i : 60; char d; };
#pragma pack()
struct Big { __int128 i : 200; int j : 3; };
struct Two { int n : 128; };
struct Two two(Two t, int k) { t.n += k; return t; }
template <class T> void bytes(const T &t) {
  auto p = reinterpret_cast<const unsigned char *>(&t);
  for (unsigned i = 0; i < sizeof t && i < 80; i++) printf("%02x", p[i]);
  printf(" %d %d\n", (int)sizeof(T), (int)alignof(T));
}
template <class T> T zero() { T t; memset(&t, 0, sizeof t); return t; }
constexpr int folded() { B b{}; b.b = true; b.s = -3; b.u = 6; b.l = -5; b.e = 9; return b.b + b.s + b.u + b.l + b.e; }
static_assert(folded() == 8);
int main() {
  A a = zero<A>(); a.n = -2; bytes(a);
  B b = zero<B>(); b.c = 1; b.b = true; b.d = true; b.s = -2; b.u = 5; b.l = -7; b.e = 3; bytes(b);
  printf("%d %d %d %d %ld %d\n", b.b, b.d, b.s, b.u, (long)b.l, b.e);
  C1 c = zero<C1>(); c.c = 2; c.s = -4; c.u = 100; c.v = -9; c.w = 7; c.v += 3; bytes(c);
  printf("%d %d %d %d %d\n", c.c, c.s, c.u, c.v, c.w);
  P p = zero<P>(); p.c = 2; p.s = -4; p.t = 77; p.d = 7; bytes(p); printf("%d %d %d\n", p.s, p.t, p.d);
  U u = zero<U>(); u.n = -7; bytes(u); u.c = 3; bytes(u);
  T1<int, 40> x = zero<T1<int, 40>>(); x.t = -1; x.d = 1; bytes(x);
  T1<short, 300> y = zero<T1<short, 300>>(); y.t = -1; y.d = 1; bytes(y);
  T2<int> z = zero<T2<int>>(); z.t = -1; z.d = 1; bytes(z);
  T2<long> zl = zero<T2<long>>(); zl.t = -1; zl.d = 1; bytes(zl);
  K k = zero<K>(); k.i = -1; k.d = 2; bytes(k);
  Big g = zero<Big>(); g.i = -3; g.j = 2; bytes(g); printf("%d %d\n", (int)g.i, g.j);
  printf("%d\n", two(Two{40}, 2).n);
  C1 l{1, -2, 3, 4, 5}; C1 m = l; m = l; printf("%d %d %d %d %d %d\n", m.c, m.s, m.u, m.v, m.w, a.n < 0);
}
