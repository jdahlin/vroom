/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.union.anon]: default member initializers in nested anonymous unions
   and structs (`this` is the innermost one; clang 23 passes the enclosing
   object at run time, so its program returns 1), brace elision and
   designators, templates, virtual bases, bit-fields */
int cnt = 0; struct D { int v; constexpr D(int x = 7) : v(x) { } ~D() { cnt++; } };
struct A { int p = 2; struct { D d; int m = 9; union { int u = 9; char c; }; int w = m + d.v - 5; }; A() { } A(int x) : d(x), u(x + 1) { } A(char) : c('q') { } };
struct Ag { int n; struct { int x = 6; int x2 = x + 1; union { int y = 4; double z; }; }; int last = y; };
template <class T, int N> struct G { T base; union { struct { T a[N]; }; T b[N]; }; T sum() const { T s = base; for (int i = 0; i < N; i++) s += a[i]; return s; } G(T t) : base(t), b{} { for (int i = 0; i < N; i++) b[i] = t; } };
template <class T> struct H { struct { T t = T(4); union { T u; char c; }; }; H() : u(t + 1) { } T get() { return this->u + this->t; } };
struct Vb { virtual int f() { return 1; } union { int vi; float vf; }; Vb() : vi(3) { } }; struct Vc : virtual Vb { union { int ci; }; int f() override { return vi + ci; } Vc() : ci(4) { } };
struct Bf { union { struct { unsigned lo : 4, hi : 12; }; unsigned short all; }; };
constexpr int ce() { Ag a{5}; Ag b{.n = 6, .y = 1}; Ag c = a; c.z = 2.0; return a.x + a.last + b.x + b.y + b.last + (c.z == 2.0); }
static_assert(ce() == 6 + 4 + 6 + 1 + 1 + 1);
int uses(Ag a) { return a.x + a.y; }
union Un { struct { int f0; Un *next; }; char raw[16]; };
int main() {
  { A a; if (a.d.v != 7 || a.u != 9 || a.w != 11) return 1; A b(5); if (b.d.v != 5 || b.u != 6 || b.w != 9) return 2; A c('x'); if (c.c != 'q' || c.d.v != 7) return 3; } if (cnt != 3) return 4;
  int n = 5; Ag g{n}; if (g.x != 6 || g.x2 != 7 || g.y != 4 || g.last != 4) return 5; Ag g2{n, {.z = 2.5}}; if (g2.z != 2.5 || g2.x2 != 7) return 6; if (uses(g) != 10 || uses({3}) != 10) return 7;
  Ag *gp = &g; gp->y = 8; int Ag::*mp = &Ag::y; if (gp->*mp != 8) return 8;
  G<int, 3> t(4); if (t.sum() != 16) return 9; H<long> h; if (h.get() != 9) return 10;
  Vc v; Vb &vb = v; if (vb.f() != 7) return 11; Vc v2(v); if (v2.f() != 7) return 12;
  Bf bf{}; bf.lo = 3; bf.hi = 5; if (bf.all != 0x53) return 13;
  Un u1{}, u2{.next = &u1}; if (u2.next != &u1 || u2.f0) return 14;
  Ag arr[3] = {{1}, {2, {4}}, {.n = 3, .x = 1, .y = 2}}; if (arr[0].last != 4 || arr[1].x != 4 || arr[1].y != 4 || arr[1].x2 != 5 || arr[2].y != 2 || arr[2].last != 2) return 15;
  for (int i = 0; i < 2; i++) { union { int k; char kc[4]; }; k = i; if (kc[0] != i) return 16; }
  return 0; }
