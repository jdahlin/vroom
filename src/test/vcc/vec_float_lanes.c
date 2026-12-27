/*% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* GNU vectors of float lanes with no vector instruction (_Float16, long double,
   __float128): negation and comparisons flipped a double's sign bit, and with
   AVX compared with cmpps.  float and double beside them. */
int printf(const char*, ...);
#ifndef LANES_TARGET
#define LANES_TARGET
#endif
#define T(NAME, E) \
 typedef E NAME __attribute__((vector_size(32))); typedef E NAME##6 __attribute__((vector_size(64))); \
 LANES_TARGET static void NAME##t(void){ volatile int k=2; NAME a={1.5,-k}, b={1,1}; NAME q=a*a-b, n=-a, s=a+b; \
  printf(#NAME " %g %g %g %g %g %d %d %d %d\n",(double)q[0],(double)q[1],(double)n[0],(double)n[1],(double)s[1], \
   (int)(q<a)[0],(int)(q>a)[1],(int)(a==a)[0],(int)(a!=a)[1]); \
  NAME##6 w={1.5,-k}, m=-w; printf(#NAME " %g %g %d\n",(double)m[0],(double)m[1],(int)(w<m)[1]); }
T(LD, long double) T(H, _Float16) T(F, float) T(D, double)
#ifdef __x86_64__
T(Q, __float128)
#endif
int main(void){ LDt(); Ht(); Ft(); Dt();
#ifdef __x86_64__
 Qt();
#endif
 return 0; }
