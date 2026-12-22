// std: c++20
/* cxx-run-flags: -fsema2 */
/* cxx-run-requires: os!=windows */
/* [ext:gnu_attributes] packed members of the types of two words */
extern "C" int printf(const char*, ...);
typedef __int128 I; typedef unsigned __int128 U;
struct __attribute__((packed)) S { char c; I w; long double l; long double q; char d; U a[2]; };
static void p(U v) { printf("%llx:%llx ", (unsigned long long)(v >> 64), (unsigned long long)v); }
S g{1, (I)5 << 90, 2.5L, 3.5, 4, {7, 8}};
__attribute__((noinline)) void f(S* s) { s->w += 3; s->w = s->w * 7; ++s->w; s->w--; s->l += 1; s->q *= 2; s->a[1] += s->a[0]; }
int main() { S s[2] = {{1, 2, 3.0L, 4.0, 5, {1,2}}, g}; volatile int i = 1; f(&s[i]); f(&s[0]); I x = s[i].w; long double y = s[i].l; long double z = s[i].q; p(x); p(s[0].w); p(s[i].a[1]); printf("%Lf %f %Lf\n", y, (double)z, s[0].l);
  volatile S v{}; v.w = 9; v.w += 1; p(v.w); S c = s[1]; c.w = s[0].w; p(c.w); new S(s[0]); printf("\n"); }
