/* vcc-xfail-host: Apple's boolean vector ABI is not checked here */
#include "bv.h"
#define DEF(N) \
 B##N flip##N(B##N v, int k) { \
  v[k % N] = !v[k % N]; \
  return v; \
 } \
 unsigned sum##N(int pad, B##N v, int tail) { \
  unsigned s = 0; \
  for (int i = 0; i < N; i++) s = s * 3 + v[i]; \
  return s + pad * tail; \
 } \
 B##N make##N(unsigned x) { \
  B##N v; \
  for (int i = 0; i < N; i++) v[i] = (x >> (i % 29)) & 1; \
  return v; \
 }
DEF(5) DEF(6) DEF(7) DEF(9) DEF(16) DEF(17) DEF(32) DEF(40) DEF(63) DEF(64) DEF(100) DEF(128)
