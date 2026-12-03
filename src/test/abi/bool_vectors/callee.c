/* vcc-xfail-host: Apple's boolean vector ABI is not checked here */
#include "bv.h"
/* (through their bytes: lane access is a bit-field, which VIR does not
   lower yet, and these test the passing) */
#define DEF(N, T) \
 B##N flip##N(B##N v, int k) { \
  T x = __builtin_bit_cast(T, v); \
  x ^= (T)(1u << (k % N)); \
  return __builtin_bit_cast(B##N, x); \
 } \
 unsigned bits##N(int pad, B##N v) { \
  return (__builtin_bit_cast(T, v) & ((1u << N) - 1)) + pad; \
 } \
 B##N make##N(unsigned x) { return __builtin_bit_cast(B##N, (T)x); }
DEF(2, unsigned char) DEF(3, unsigned char) DEF(4, unsigned char)
DEF(5, unsigned char) DEF(8, unsigned char) DEF(9, unsigned short)
DEF(16, unsigned short)
