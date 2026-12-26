#include <stdio.h>
#include "rec.h"

int main(void)
{
	struct mixed a = give_mixed(2);
	struct one b = give_one(4);
	struct inner c = { 5, { { 6 } } };
	struct elements d = { 7, { 8, 9 } };
	struct real e = give_real(10);
	struct whole f;
	struct none g = { .b = 13 };
	union either h = { 14 };
	_Atomic(struct pair) i = give_pair(15);
	struct pair p = { 11, 12 };

	f.p = p;
	printf("%ld\n", take(1, a, b, c, d, e, f, g, h, i, 17, 18));
	printf("%ld\n", sum(2, a, 3, give_mixed(5), 7));
	return 0;
}
