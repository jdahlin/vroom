#include <stdio.h>
#include "ov.h"
int main(void)
{
	struct a32 x = {{1, 2, 3}};
	struct a64 y = make64(7);
	t64 z = maket(9, 4.5);
	if (y.v[0] != 7 || y.v[4] != 35)
		return 1;
	if (z.c != 9 || z.d != 4.5)
		return 2;
	if (take32(4, x, 100) != 4 + 3 + 10 + 21 + 100 + 1000)
		return 3;
	long long s = 2;
	for (int i = 0; i < 5; i++)
		s = s * 11 + y.v[i];
	if (take64(y, 2) != s + 1000000)
		return 4;
	if (many(1, 2, 3, 4, 5, 6, 7, 8, y, x, z, 9) !=
	    1 + 4 + 9 + 16 + 25 + 36 + 49 + 64 + 35 * 9 + 30 + 99 + 48 + 117 +
	        300000)
		return 5;
	struct h32 h = {{1, 2, 3, 4}};
	if (takeh(1, h, 1, 1, 1, 1, h, 3) != 1 + 2 + 12 + 4 + 10 + 28 + 3 + 2000)
		return 6;
	printf("ok\n");
	return 0;
}
