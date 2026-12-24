/* A vector chosen by a condition: a mask made of it (csetm, dup) and a bitwise choice, no branch.
 *
 * Why: if-conversion makes such a select wherever both arms are values, and the arm64 lowering
 * refused it.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: _Z4pickiDv4_iDv4_j: 0xda9f
 * NO-MATCH: _Z4pickiDv4_iDv4_j: (cbn?z|b\.)
 */
typedef int V __attribute__((vector_size(16)));
typedef unsigned U __attribute__((vector_size(16)));
V pick(int n, V x, U y) { return n > 3 ? x : (V)y; }
