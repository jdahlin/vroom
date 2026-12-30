/* [basic.lookup.unqual]/1: what a name is, asked before and after it is hidden,
   declared later and declared in a namespace opened again; a block of so many
   names that every name may be one of them, around a using-directive's */
namespace A { typedef int T; int f(int) { return 1; } }
int g() { return 10; }
namespace U { int nominated = 7; }
int names() {
  int a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,b0,b1,b2,b3,b4,b5,b6,b7,b8,b9;
  int c0,c1,c2,c3,c4,c5,c6,c7,c8,c9,d0,d1,d2,d3,d4,d5,d6,d7,d8,d9;
  int e0,e1,e2,e3,e4,e5,e6,e7,e8,e9,f0,f1,f2,f3,f4,f5,f6,f7,f8,f9;
  int h0,h1,h2,h3,h4,h5,h6,h7,h8,h9;
  { using namespace U; { { return nominated; } } }
}
struct S { int v; S(int x) : v(x + 100) {} operator int() const { return v; } };
int conv() {
  int r = S(1);
  { auto S = [](int x) { return x + 1; }; r += S(1); }
  r += S(1);
  return r;
}
int shadow() {
  typedef int Q; int x = 3; int r = 0;
  { Q * x1 = &x; r += *x1; }
  { int Q = 4; r += Q * x; }
  { Q * x2 = &x; r += *x2; }
  return r;
}
namespace R { int before(){ return 1; } }
int late = 1;
namespace R { int q0() { return late; } typedef long late2; int late = 5; int q1() { return late; } late2 q2(){ late2 z = 6; return z; } }
int main() {
  if (names() != 7) return 1;
  if (conv() != 204) return 2;
  if (shadow() != 18) return 3;
  if (R::q0() != 1 || R::q1() != 5 || R::q2() != 6) return 4;
  return 0;
}
