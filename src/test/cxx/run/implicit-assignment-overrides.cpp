/* [class.copy.assign]/2, [class.virtual]/2: an implicit assignment operator
   that overrides a virtual one of a base class: its place in the virtual
   table, its thunks and its definition, which nothing but the table uses */
int log_;
struct M { int v; M(int v) : v(v) {} M(const M &o) = default; M &operator=(const M &o) { v = o.v; log_ += 1; return *this; } M &operator=(M &&o) { v = o.v; o.v = -1; log_ += 10; return *this; } };
struct D;
struct Pad { virtual void pad(); long p = 0; }; void Pad::pad() {}
struct B { virtual D &operator=(const D &) = 0; virtual int id() { return 1; } long b = 7; };
struct D : Pad, B { M m; D(int v) : m(v) {} virtual int own() { return 5; } };
struct E2; struct Bm { virtual E2 &operator=(E2 &&) = 0; }; struct E2 : Bm { M m; E2(int v) : m(v) {} };
struct F : D { F(int v) : D(v) {} int own() override { return 6; } };
struct V; struct VB { virtual V &operator=(const V &) = 0; int q = 3; }; struct V : virtual VB { M m; V(int v) : m(v) {} };
template <class T> struct TD; template <class T> struct TB { virtual TD<T> &operator=(const TD<T> &) = 0; }; template <class T> struct TD : TB<T> { T t; M m; TD(int v) : t(v), m(v) {} };
/* (over two overriders of a virtual base's: covariant, through a base between) */
/* (Microsoft's ABI has no table for it: clang refuses it there too) */
#ifndef _MSC_VER
struct Join;
struct Root { virtual Root &operator=(const Join &) = 0; long r = 1; };
struct Left : virtual Root { Left &operator=(const Join &) override = 0; long l = 2; };
struct Right : virtual Root { Right &operator=(const Join &) override = 0; long s = 3; };
struct Join : Left, Right { M m; Join(int v) : m(v) {} };
#endif
int main() {
  D a(1), b(2); B &r = a; D &x = (r = b);
  if (&x != &a || a.m.v != 2 || log_ != 1 || a.own() != 5 || r.id() != 1) return 1;
  E2 c(3), d(4); Bm &s = c; s = static_cast<E2 &&>(d);
  if (c.m.v != 4 || d.m.v != -1 || log_ != 11) return 2;
  F f(9); B &rf = f; rf = b; if (f.m.v != 2 || f.own() != 6 || log_ != 12) return 3;
  V v(1), w(8); VB &vb = v; vb = w; if (v.m.v != 8 || log_ != 13) return 4;
  TD<int> t(1), u(6); TB<int> &tb = t; tb = u; if (t.t != 6 || t.m.v != 6 || log_ != 14) return 5;
  a = b; if (log_ != 15) return 6;
#ifndef _MSC_VER
  Join j(1), k(2); int before = log_;
  Right &right = static_cast<Right &>(j) = k; if (&right != &j || j.m.v != 2) return 7;
  Root &root = static_cast<Root &>(j) = k; if (&root != &j || log_ != before + 2) return 8;
#endif
  return 0;
}
