/* vcc-skip-arm64: clang refuses _BitInt over 128 bits on arm64 */
#include "big.h"
#define DEF(N) \
 S##N add##N(S##N a, S##N b) { return a + b; } \
 U##N xorn##N(int k, U##N a, long m, U##N b) { return (a ^ b) - (U##N)(k + m); } \
 int less##N(S##N a, S##N b) { return (a < b) * 4 + (a == b) * 2 + (a != b); } \
 U##N widen##N(long v) { return (U##N)v; } \
 long narrow##N(S##N v) { return (long)v; } \
 S##N call##N(S##N v) { return add##N(v, v) - v; }
DEF(129) DEF(192) DEF(200) DEF(255) DEF(256) DEF(511)
