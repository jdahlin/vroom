/* Records aligned to 32 or 64 bytes by value: over 16 bytes, so by
   reference to a copy aligned as the type, results through x8 (arm64);
   in memory at their alignment (x86-64).  Past the argument registers too. */
struct a32 { int v[3]; } __attribute__((aligned(32)));
struct a64 { long long v[5]; } __attribute__((aligned(64)));
typedef struct { char c; double d; } __attribute__((aligned(64))) t64;

long long take32(int k, struct a32 x, long long tail);
long long take64(struct a64 x, int k);
long long many(long a, long b, long c, long d, long e, long f, long g,
               long h, struct a64 x, struct a32 y, t64 z, long i);
struct a64 make64(long long seed);
t64 maket(char c, double d);
struct h32 { double d[4]; } __attribute__((aligned(32)));
double takeh(double a, struct h32 x, double b, double c, double d, double e,
             struct h32 y, int k);
long long aligned_ok(const void *p, unsigned al);
