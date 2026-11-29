/* [ext:clang_type_traits] P2786's trivially relocatable for classes with
   defaulted copy and move members */
#define R(T) __builtin_is_cpp_trivially_relocatable(T)
struct A { A() = default; A(A &&) = default; A(const A &) = default; int v; };
struct B { B(B &&) = default; B &operator=(B &&) = default; int v; };
struct C { C(const C &) = default; C &operator=(const C &) = default; int v; };
struct D { D(D &&) = default; D(const D &) = delete; int v; };
struct M { M(const M &) = delete; };
struct F { F &operator=(F &&) = default; const int c; };
struct G { G(const G &) = default; G(G &&) = delete; int v; };
struct H { H &operator=(H &&) = delete; H(H &&) = default; };
struct I { I(I &&) = default; I &operator=(const I &) = delete; };
template <class T, bool V> struct check {};
extern "C" int printf(const char *, ...);
int main() { int r = 0, i = 0;
#define P(T) r |= R(T) << i++;
P(A) P(B) P(C) P(D) P(F) P(G) P(H) P(I)
printf("%x\n", r); return r != 6; }
