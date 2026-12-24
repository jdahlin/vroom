/* an array's size in bytes fits in 61 bits, as clang's */
typedef int big[1L<<40][1L<<40];
unsigned long z = sizeof(big);
extern char most[0x1fffffffffffffff];
extern char more[0x2000000000000000];
extern int unsigned_bound[0xffffffffffffffff];
struct G { char a[0x4000000000000000]; };
struct H { int a[1L<<57]; };
extern struct H h[8];
void f(int n) { int v[n][1L<<62]; int (*p)[1L<<62]; }
unsigned long t = sizeof(char[1000][1L<<60]);
