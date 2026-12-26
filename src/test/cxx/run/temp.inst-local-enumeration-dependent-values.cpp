/* [temp.inst], [dcl.enum]: a local enumeration of a template whose values depend on its arguments, each
   named by a later enumerator, a case label, an array bound and a local class */
template<typename T> int f() { enum { n = sizeof(T), m, k = m * 2 }; int a[k]; return n + m + (int)sizeof(a); }
template<typename T> int g() { enum class E { n = sizeof(T), m }; return (int)E::n + (int)E::m; }
template<typename T> int h() { enum { n = 3, m }; enum Q { q = m }; Q v = q; return m + sizeof(T) + v; }
int main() { return !(f<int>() == 4+5+40 && f<char>() == 1+2+16 && g<int>() == 9 && h<int>() == 12); }
template<typename T> constexpr auto lam() { return [](auto x) { enum { a = sizeof(T), b = sizeof(x), c }; return a * 100 + b * 10 + c; }; }
template<typename T, int N> struct S { static constexpr int f() { enum { mask = (1 << N) - 1, bits = N }; struct L { char d[mask]; }; return sizeof(L) + bits; } };
static_assert(lam<char>()(1) == 145);
static_assert(S<int, 3>::f() == 10 && S<int, 4>::f() == 19);
template<typename T> constexpr int sw(T v) { enum K : unsigned char { A = T(1), B = A + 1 }; switch (K(v)) { case A: return 10; case B: return 20; } return 0; }
static_assert(sw(1) == 10 && sw(2L) == 20 && sw('\3') == 0);
namespace n0 {
template<typename T> constexpr int s1() { enum K : unsigned char { A = T(1) , B = A }; int a[B]; return sizeof(a); }
static_assert(s1<int>() == 4);
template<typename T> constexpr int s4() { enum K : unsigned char { A = T(2), B = A + 1 }; int a[A+1]; return sizeof(a); }
static_assert(s4<int>() == 12);
template<typename T> constexpr int s5() { enum K : unsigned char { A = T(2), B = T(A+1) }; int a[B]; return sizeof(a); }
static_assert(s5<int>() == 12);
template<typename T> constexpr int s6() { enum K : unsigned char { A = T(2), B = A + T(0) }; int a[B]; return sizeof(a); }
static_assert(s6<int>() == 8);
}
namespace n1 {
template<typename T> constexpr int a() { enum K : unsigned char { A = T(1), B = A + 1 }; return A; }
static_assert(a<int>() == 1);
template<typename T> constexpr int b() { enum K : unsigned char { A = T(1), B = A + 1 }; return B; }
static_assert(b<int>() == 2);
template<typename T> constexpr int c() { enum K { A = T(1), B = A + 1 }; return A*10+B; }
static_assert(c<int>() == 12);
template<typename T> constexpr int d() { enum K : unsigned char { A = 1, B = A + sizeof(T) }; return A*10+B; }
static_assert(d<int>() == 15);
template<typename T> constexpr int e() { enum class K : unsigned char { A = T(1), B = A + 1 }; return (int)K::A*10+(int)K::B; }
static_assert(e<int>() == 12);
template<typename T> struct F { enum K : unsigned char { A = T(1), B = A + 1 }; };
static_assert(F<int>::B == 2);
}
namespace n2 {
template<typename T> constexpr int sw(T v) { enum class K : unsigned char { A = T(1), B = 2 }; switch (K(v)) { case K::A: return 10; case K::B: return 20; } return 0; }
static_assert(sw(1) == 10);
template<typename T> constexpr int s2(T v) { enum K : unsigned char { A = T(1) }; return A; }
static_assert(s2(1) == 1);
template<typename T> constexpr int s3(T v) { enum K : unsigned char { A = T(1) }; return K(v) == A; }
static_assert(s3(1) == 1);
template<typename T> constexpr int s4(T v) { enum K : unsigned char { A = T(1) }; return int(K(v)); }
static_assert(s4(1) == 1);
template<typename T> constexpr int s5(T v) { enum K : unsigned char { A = T(1) }; return bool(A); }
static_assert(s5(1) == 1);
template<typename T> constexpr int s6(T v) { enum K : int { A = T(1) }; if (K(v) == A) return 1; if (v == A) return 2; return 0; }
static_assert(s6(1) == 1);
}
namespace n3 {
template<typename T> constexpr int sw(T v) { enum K : unsigned char { A = T(1), B = A + 1 }; switch (K(v)) { case B: return 20; } return 0; }
static_assert(sw(1) == 0);
template<typename T> constexpr int s3(T v) { enum K : unsigned char { A = T(1), B = A + 1 }; switch (K(v)) { case (K)(A + 1): return 20; } return 0; }
static_assert(s3(1) == 0);
template<typename T> constexpr int s4(T v) { enum K : unsigned char { A = T(1), B = A + 1 }; int a[B]; return sizeof(a); }
static_assert(s4(1) == 8);
template<typename T> struct S { enum K : unsigned char { A = T(1), B = A + 1 }; static constexpr int f(T v) { switch (K(v)) { case B: return 20; } return 0; } };
static_assert(S<int>::f(1) == 0);
}
