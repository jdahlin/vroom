/* An always_inline function is inlined however large its caller has become.
 *
 * Why: the caller's ceiling of 40000 instructions, meant for the inliner's own choices, held for always_inline too:
 * simdjson's indexer kept 14 calls of 64-parameter wrappers and ran at half its speed.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * NO-MATCH: _Z5largePj: call
 */
[[gnu::always_inline]] inline void step(unsigned *p, unsigned a, unsigned b)
{
    p[0] = (p[0] ^ a) * 0x9e3779b1u + p[1];
    p[1] = (p[1] ^ b) * 0x85ebca77u + p[2];
    p[2] = (p[2] + a) * 0xc2b2ae3du ^ p[3];
    p[3] = (p[3] + b) * 0x27d4eb2fu ^ p[0];
}

#define FOUR(n) step(p, n, n + 1), step(p, n + 2, n + 3), step(p, n + 4, n + 5), step(p, n + 6, n + 7);
#define SIXTEEN(n) FOUR(n) FOUR(n + 8) FOUR(n + 16) FOUR(n + 24)
#define SIXTY_FOUR(n) SIXTEEN(n) SIXTEEN(n + 32) SIXTEEN(n + 64) SIXTEEN(n + 96)
#define MANY(n) SIXTY_FOUR(n) SIXTY_FOUR(n + 128) SIXTY_FOUR(n + 256) SIXTY_FOUR(n + 384)

void large(unsigned *p)
{
    MANY(0) MANY(512) MANY(1024) MANY(1536) MANY(2048) MANY(2560) MANY(3072) MANY(3584)
}
