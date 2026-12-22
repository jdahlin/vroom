/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.conv.fct]: conversion functions of a class, of its base, virtual,
   defined outside their class, deduced, explicit; to values, references and
   classes, and in the contextual conversions, switch conditions, array
   bounds and constant expressions */
struct A { int v; operator int() const { return v; } };
struct P { int *p; operator int *() { return p; } operator bool() const = delete; };
struct B { int v; explicit operator bool() const { return v != 0; } };
struct R { int v; operator int &() { return v; } };
struct T { template <class U> operator U() const { return U(7); } };
struct D : A { };
struct Y { int y; }; 
struct Z { int z; operator Y() const { Y r{z + 1}; return r; } };
struct V { virtual operator int() const { return 1; } virtual ~V() {} };
struct W : V { operator int() const override { return 2; } };
struct O { int v; operator int() const; };
O::operator int() const { return v * 2; }
struct AU { operator auto() const { return 9; } };
struct E { int v; constexpr E(int x) : v(x) {} constexpr operator int() const { return v; } };
int f(int x) { return x; }
int g(double) { return 1; } int g(int) { return 2; }
int main() {
  int r = 0;
  A a{5}; int i = a; if (i != 5) r |= 1;
  if (f(a) != 5) r |= 1;
  int q = 3; P p{&q}; int *pp = p; if (*pp != 3) r |= 2;
  B b{1}, n{0}; if (!b) r |= 4; if (n) r |= 4; if (b && n) r |= 4; bool c(b); if (!c) r |= 4;
  while (n) r |= 4;
  if ((b ? 1 : 2) != 1) r |= 4;
  R rr{4}; int &ri = rr; ri = 6; if (rr.v != 6) r |= 8;
  const int &cr = a; if (cr != 5) r |= 8;
  T t; long l = t; if (l != 7) r |= 16;
  D d; d.v = 11; int di = d; if (di != 11) r |= 16;
  Z z{1}; Y y = z; Y y2(z); if (y.y != 2 || y2.y != 2) r |= 32;
  W w; V &vr = w; int vi = vr; if (vi != 2) r |= 32;
  O o{4}; if (static_cast<int>(o) != 8 || int(o) != 8 || (int)o != 8) r |= 64;
  AU au; int ai = au; if (ai != 9) r |= 64;
  if (g(a) != 2) r |= 64;
  constexpr E e(4); int arr[e]; if (sizeof arr != 16) r |= 128; static_assert(e == 4);
  switch (a) { case 5: break; default: r |= 128; }
  if (a.operator int() != 5) r |= 128;
  if (a + 1 != 6) r |= 1; if (a == 5) ; else r |= 1; if (-a != -5) r|= 1;
  return r != 0;
}
