/* records with an _Atomic member, or _Atomic themselves, by value across
   compilers: x86-64 has them in memory whatever their size, arm64 as any
   other record; an _Atomic scalar is passed as its value */
#include <stdarg.h>
struct pair { int x, y; };
struct mixed { _Atomic(int) a; long t; };
struct one { _Atomic(int) a; };
struct inner { int b; struct one s[1]; };
struct elements { int b; _Atomic(short) s[2]; };
struct real { _Atomic(double) d; };
struct whole { _Atomic(struct pair) p; };
struct none { _Atomic(int) a[0]; int b; };
union either { _Atomic(int) a; int b; };

long take(int k, struct mixed a, struct one b, struct inner c, struct elements d, struct real e, struct whole f,
	  struct none g, union either h, _Atomic(struct pair) i, _Atomic(int) j, int last);
struct mixed give_mixed(int);
struct one give_one(int);
struct real give_real(int);
_Atomic(struct pair) give_pair(int);
long sum(int n, ...);	/* n of struct mixed, each followed by an int */
