// Declarations the rules of S1a find ill-formed, one per line, and their
// near misses that are well-formed: vtest suite cxx-sema compares each
// verdict with clang's.
static extern int h;
int &r;
const int k;
void v;
int arr[];
int (&ar)[3][];
int f2(void, int);
int f3(const void);
int f5(void x);
int f6()[3];
int (f6b())(int);
int x;
long x;
int y;
int y;
int f7();
long f7();
int f8();
static int f8();
int w;
void w();
typedef int T2;
typedef long T2;
extern int u3;
static int u3;
typedef int &RR;
int &&*p;
int &&&rrr;
int &a5[3];
extern RR *pr;
void fa[2];
short long sl;
int int ii;
char int ci;
double int di;
short short ss;
signed double sd;
long long long lll;
unsigned short int usi;
long long int lli;
long double ldd;
struct M1 { mutable const int c; };
struct M2 { mutable int &r; };
struct M3 { static mutable int s; };
struct M4 { mutable void f(); };
struct M5 { mutable int *const q; };
struct M6 { mutable typedef int T; };
struct M7 { mutable int a; mutable const int *p; mutable int arr[2]; };
struct M8 { mutable int a; };
void m8(const M8 &s) { s.a = 1; }
void m9(const M7 &s) { s.arr[1] = 1; s.p = 0; }
struct M10 { int a; };
void m10(const M10 &s) { s.a = 1; }
