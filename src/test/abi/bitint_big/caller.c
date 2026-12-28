/*% skip when=os:emscripten why=clang refuses _BitInt over 128 bits on WebAssembly, and so does vcc */
/* vcc-skip-arm64: clang refuses _BitInt over 128 bits on arm64 */
#include <stdio.h>
#include "big.h"
#define CHECK(N) { \
 S##N a = ((S##N)0x123456789abcdefLL << (N - 70)) + 77, b = -((S##N)5 << (N / 2)); \
 U##N u = (U##N)a * 3 + 1, w = ~(U##N)b; \
 if (add##N(a, b) != a + b) return N; \
 if (xorn##N(3, u, -9, w) != ((u ^ w) - (U##N)(3 - 9))) return N + 1000; \
 if (less##N(a, b) != 1 || less##N(b, a) != 5 || less##N(a, a) != 2) return N + 2000; \
 if (widen##N(-2) != (U##N)-2 || narrow##N(a) != (long)a) return N + 3000; \
 if (call##N(a) != a) return N + 4000; \
 }
int main(void) {
 CHECK(129) CHECK(192) CHECK(200) CHECK(255) CHECK(256) CHECK(511)
 printf("ok\n");
 return 0;
}
