// std: c++20
/* cxx-run-flags: -fsema2 */
/* cxx-run-requires: os!=windows */
/* [class.bit] bit-fields of __int128: layout, constant evaluation, static
   data, reads and writes in the bytes that hold them */
extern "C" int printf(const char*, ...);
typedef __int128 I; typedef unsigned __int128 U;
struct A { I a : 100; U b : 28; };
struct B { char c; U a : 1; U b : 65; I d : 62; };
struct C { I x : 128; };
struct D { U a : 64; U b : 64; U c : 3; I d : 7; volatile U e : 90; };
struct E { int i : 3; I j : 80; char k; U m : 120; };
void p(U v) { printf("%016llx%016llx ", (unsigned long long)(v >> 64), (unsigned long long)v); }
constexpr A ca{-5, 7}; constexpr B cb{'x', 1, ((U)1 << 64) + 9, -3};
static_assert(ca.a == -5 && ca.b == 7 && cb.b == ((U)1<<64)+9 && cb.d == -3);
constexpr I ce() { A a{}; a.a = ((I)1 << 99); a.a += -1; a.b = 0x1234567; a.b++; return a.a + a.b; }
static_assert(ce() != 0);
A ga{((I)1 << 98) + 3, 5}; D gd{1, 2, 3, -4, ((U)1 << 89) + 1}; E ge{1, -((I)1<<70), 'k', (U)-1};
int main() {
  printf("%d %d %d %d %d\n", (int)sizeof(A), (int)sizeof(B), (int)sizeof(C), (int)sizeof(D), (int)sizeof(E));
  p(ga.a); p(ga.b); p(gd.a); p(gd.b); p(gd.c); p(gd.d); p(gd.e); p(ge.i); p(ge.j); p(ge.m); printf("\n");
  p(ca.a); p(cb.b); p(cb.d); p(ce()); printf("\n");
  A a = {1, 2}; volatile int k = 3; a.a = ((I)k << 97) | k; a.b = (U)k * 123456789; p(a.a); p(a.b); printf("\n");
  a.a += 5; a.a <<= 3; a.a >>= 2; a.a ^= -1; a.b -= 7; ++a.a; a.b++; a.b--; a.a--; p(a.a); p(a.b); p(a.a++); p(++a.b); p(a.a); printf("\n");
  B b{}; b.a = 3; b.b = (U)-1; b.d = (I)-1 << 60; p(b.a); p(b.b); p(b.d); p(b.c); printf("\n");
  C c; c.x = -(I)k; p(c.x); c.x = c.x * c.x; p(c.x); printf("%d\n", c.x > 0);
  D d{}; d.e = (U)k << 88; d.e += 1; d.e++; p(d.e); d.d = 100; p(d.d); d.c = 9; p(d.c); printf("\n");
  E e{}; e.j = k; e.j *= -((I)1 << 75); p(e.j); e.m = (U)-1 / k; p(e.m); e.k = 1; p(e.k); printf("\n");
  int x = a.b; long long y = a.a; p(x); p(y); p(a.a + 1); p(a.b + 1); printf("%d %d\n", a.a < 0, a.b > (U)5);
}
