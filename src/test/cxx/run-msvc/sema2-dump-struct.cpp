/* cxx-run-flags: -fsema2 */
/* [ext:clang_builtin_functions] __builtin_dump_struct: every format */
#include <stdio.h>
struct VB { int v; };
struct Base : virtual VB { long l; unsigned char uc; char c; bool b; float f; double d; long double ld; const char *s; void *vp; };
enum E { e1 }; enum class EC : short { a = 3 }; enum class CC : char { a = 'q' };
union U { int a; unsigned b; };
struct Bits { int x : 3; int : 4; long long ll : 40; };
struct A : Base { Bits bits; unsigned u; E e; EC ec; CC cc; U u2; union { int q; float r; }; struct { int z; } un; const wchar_t *w; unsigned long ul; };
template<class T> void show(const T &t) { __builtin_dump_struct(&t, printf); }
struct Printer { int n; template<class... T> void operator()(const char *f, T... t) { n++; printf(f, t...); } void operator()(const char *f) { n++; printf("%s", f); } };
int sum(int by, const char *f, ...) { return by; }
int main() {
  A a{}; a.v = 5; a.l = -4; a.uc = 200; a.c = 'c'; a.b = true; a.f = 1.5f; a.d = 2.25; a.ld = 3.5L; a.s = "text"; a.bits.x = -2; a.u = 7; a.e = e1; a.ec = EC::a; a.cc = CC::a; a.u2.a = 9; a.q = 11; a.un.z = 12; a.w = L"wide"; a.ul = 13; a.bits.ll = -14;
  show(a);
  A *p = &a;
  __builtin_dump_struct(p++, &printf);
  if (p != &a + 1) return 1;
  Printer pr{};
  VB v{3};
  __builtin_dump_struct(&v, pr);
  printf("%d calls\n", pr.n);
  __builtin_dump_struct(&v, sum, 4);
}
