// Declarations the rules of S1a find ill-formed, one per line, and their
// near misses that are well-formed: vtest sema compares each
// verdict with clang's.
static extern int h; /*% error */
int &r; /*% error */
const int k; /*% error */
void v; /*% error */
int arr[]; /*% error */
int (&ar)[3][]; /*% error */
int f2(void, int); /*% error */
int f3(const void); /*% error */
int f5(void x); /*% error */
int f6()[3]; /*% error */
int (f6b())(int); /*% error */
int x;
long x; /*% error */
int y;
int y; /*% error */
int f7();
long f7(); /*% error */
int f8();
static int f8(); /*% error */
int w;
void w(); /*% error */
typedef int T2;
typedef long T2; /*% error */
extern int u3;
static int u3; /*% error */
typedef int &RR;
int &&*p; /*% error */
int &&&rrr; /*% error */
int &a5[3]; /*% error */
extern RR *pr; /*% error */
void fa[2]; /*% error */
short long sl; /*% error */
int int ii; /*% error */
char int ci; /*% error */
double int di; /*% error */
short short ss;
signed double sd; /*% error */
long long long lll; /*% error */
unsigned short int usi;
long long int lli;
long double ldd;
struct M1 { mutable const int c; }; /*% error */
struct M2 { mutable int &r; }; /*% error */
struct M3 { static mutable int s; }; /*% error */
struct M4 { mutable void f(); }; /*% error */
struct M5 { mutable int *const q; }; /*% error */
struct M6 { mutable typedef int T; }; /*% error */
struct M7 { mutable int a; mutable const int *p; mutable int arr[2]; };
struct M8 { mutable int a; };
void m8(const M8 &s) { s.a = 1; }
void m9(const M7 &s) { s.arr[1] = 1; s.p = 0; }
struct M10 { int a; };
void m10(const M10 &s) { s.a = 1; } /*% error */
