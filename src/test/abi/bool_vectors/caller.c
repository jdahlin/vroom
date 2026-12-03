/* vcc-xfail-win64: Windows x64: packed boolean vectors at calls (TODO.md) */
/* vcc-xfail-host: Apple's boolean vector ABI is not checked here */
#include <stdio.h>
#include "bv.h"
#define CHECK(N) { \
 unsigned pattern = 0xa5c3u & ((1u << N) - 1); \
 B##N v = make##N(pattern); \
 if (bits##N(0, v) != pattern) return N; \
 if (bits##N(7, flip##N(v, 1)) != (pattern ^ 2u) + 7) return N + 100; \
 for (int i = 0; i < N; i++) if (v[i] != ((pattern >> i) & 1)) return N + 200; \
 }
int main(void) {
 CHECK(2) CHECK(3) CHECK(4) CHECK(5) CHECK(8) CHECK(9) CHECK(16)
 printf("ok\n");
 return 0;
}
