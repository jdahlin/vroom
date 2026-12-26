#include "rec.h"

long take(int k, struct mixed a, struct one b, struct inner c, struct elements d, struct real e, struct whole f,
	  struct none g, union either h, _Atomic(struct pair) i, _Atomic(int) j, int last)
{
	struct pair p = f.p, q = i;

	return k + a.a * 2 + a.t * 3 + b.a * 5 + c.b * 7 + c.s[0].a * 11 + d.b * 13 + d.s[1] * 17 + (long)e.d * 19 + p.x * 23 +
	       p.y * 29 + g.b * 31 + h.b * 37 + q.x * 41 + q.y * 43 + j * 47 + last * 53;
}
struct mixed give_mixed(int k) { struct mixed r = { k, k + 1 }; return r; }
struct one give_one(int k) { struct one r = { k }; return r; }
struct real give_real(int k) { struct real r = { k }; return r; }
_Atomic(struct pair) give_pair(int k) { struct pair r = { k, k + 1 }; return r; }
long sum(int n, ...)
{
	va_list ap;
	long s = 0;

	va_start(ap, n);
	while (n--) {
		struct mixed m = va_arg(ap, struct mixed);

		s += m.a * 100 + m.t * 10;
		s += va_arg(ap, int);
	}
	va_end(ap);
	return s;
}
