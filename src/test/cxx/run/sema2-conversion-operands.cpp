/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [over.match.oper]/3.3, [over.built]: the built-in operators of operands
   that conversion functions convert; [over.call.object]/2 a call through a
   pointer to function; conversions to pointers, references to a base, and
   in initializer lists */
struct I { int v; operator int() const { return v; } };
struct L { long v; operator long() const { return v; } };
struct F { double v; operator double() const { return v; } };
struct RI { int v; operator int &() { return v; } };
struct PT { int *p; operator int *() const { return p; } };
struct EB { bool b; explicit operator bool() const { return b; } };
struct X { int m; };
struct PX { X *p; operator X *() const { return p; } };
enum En { e0, e1 };
struct SE { En e; operator En() const { return e; } };
struct S1 { I i; };
struct Any { template <class T> operator T *() const { return nullptr; } template <class T> operator T &() const; };
struct Str { const char *p; operator const char *() const { return p; } char operator[](int i) const { return p[i + 1]; } };
struct M { int v; M(int x) : v(x) {} operator int() const { return v; } friend M operator+(M a, M b) { return M(a.v + b.v + 100); } };
struct Fn { using P = int (*)(int); P p; operator P() const { return p; } };
int twice(int x) { return 2 * x; }
template <class T> struct Box { T t; operator T() const { return t; } template <class U> explicit operator Box<U>() const { return Box<U>{U(t)}; } };
struct Base { int b; }; struct Der : Base { int d; };
struct ToDer { Der d; operator Der &() { return d; } };
int f1(const int &x) { return x; } int f2(int &&x) { return x; }
int f3(Base &b) { return b.b; }
int main() {
  I i{3}; L l{4}; F f{1.5}; RI ri{5}; int arr[3] = {10, 20, 30}; PT p{arr}; EB b{true};
  if (i + 1 != 4 || 1 + i != 4 || i + l != 7 || sizeof(i + l) != 8 || i * f != 4.5) return 1;
  if (-i != -3 || ~i != ~3 || +i != 3 || !i) return 2;
  ri += 2; if (ri.v != 7) return 3; ++ri; ri++; if (ri.v != 9) return 4; ri <<= 1; if (ri.v != 18) return 5;
  if (*p != 10 || p[1] != 20 || *(p + 2) != 30 || 1[p] != 20) return 6;
  if (p + 1 - p != 1) return 7;
  if (!b || !(b && b) || !(b || false)) return 8;
  X x{8}; PX px{&x}; int X::*mp = &X::m; if (px->*mp != 8) return 9;
  SE se{e1}; if (se + 1 != 2) return 10;
  int *np = Any(); if (np) return 11;
  Str s{"abc"}; if (s[1] != 'c') return 12;
  M m(1); if ((m + m).v != 102) return 13; 
  Fn fn{twice}; if (fn(4) != 8 || fn.operator Fn::P()(4) != 8) return 14;
  Box<int> bi{7}; int z = bi; if (z != 7) return 15; Box<long> bl(bi); if (bl.t != 7) return 16; Box<char> bc(bi); if (bc.t != 7) return 17;
  ToDer td{{{1}, 2}}; if (f3(td) != 1) return 18; Der &dr = td; if (dr.d != 2) return 19; Base &br = td; br.b = 5; if (td.d.b != 5) return 20;
  if (f1(i) != 3 || f2(i) != 3) return 21;
  int sw = 0; switch (i) { case 3: sw = 1; } if (!sw) return 22;
  if (i == 3) sw = 2; if (sw != 2 || i < 2 || !(i < l)) return 23;
  double d = i; if (d != 3.0) return 24;
  if (i > 2 && i) sw = 5; for (; !b;) return 25;

  int nn{i}; int ar2[2] = {i, l != 0}; if (nn + ar2[0] != 6) return 26;
  I ii[2] = {{1}, {2}}; if (ii[0] + ii[1] != 3) return 27;
  return 0;
}
