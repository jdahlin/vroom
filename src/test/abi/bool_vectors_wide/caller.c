/* vcc-xfail-win64: Windows x64: packed boolean vectors at calls (TODO.md) */
/* vcc-xfail-host: Apple's boolean vector ABI is not checked here */
#include <stdio.h>
#include "bv.h"
#define CHECK(N) { \
 unsigned pattern = 0x1a5c3e7u; \
 B##N v = make##N(pattern); \
 unsigned s = 0; \
 for (int i = 0; i < N; i++) { \
  if (v[i] != ((pattern >> (i % 29)) & 1)) return N; \
  s = s * 3 + ((pattern >> (i % 29)) & 1); \
 } \
 if (sum##N(5, v, 3) != s + 15) return N + 100; \
 B##N w = flip##N(v, 7); \
 for (int i = 0; i < N; i++) \
  if (w[i] != (v[i] ^ (i == 7 % N))) return N + 200; \
 }
int main(void) {
 CHECK(5) CHECK(6) CHECK(7) CHECK(9) CHECK(16) CHECK(17) CHECK(32) CHECK(40) CHECK(63) CHECK(64)
 CHECK(100) CHECK(128)
 printf("ok\n");
 return 0;
}
