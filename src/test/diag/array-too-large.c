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
/* ... and a record's in 60; a bound may have more than 64 bits */
struct Two { char a[1UL<<59]; char b[1UL<<59]; };
unsigned long two = sizeof(struct Two);
struct Sixteen { char a[16][1UL<<56]; char b[16][1UL<<56]; char c; };
unsigned long sixteen = sizeof(struct Sixteen);
struct Most { char a[(1UL<<60)-1]; };
unsigned long most_of_a_record = sizeof(struct Most);
union Either { char a[1UL<<60]; int b; };
unsigned long either = sizeof(union Either);
extern char wide[(__int128)1<<64];
extern char widest[(unsigned __int128)-1];
extern char negative[-(__int128)5];
