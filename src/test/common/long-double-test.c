/* long double through the C library's strtold, sqrtl and ceill and a function of our own: on the
   Microsoft ABI it is a double (8 bytes, SSE), not an x87 value passed and returned by address;
   the front end's constant folding of sqrt calls on it crashed when that was wrong */
#include <math.h>
#include <stdlib.h>

#include "check.h"

static long double fold(const char *s, int square_root, int ceiling)
{
	char *end;
	long double v = strtold(s, &end);

	if (square_root && v >= 0.0L)
		v = sqrtl(v) + 1;
	else if (ceiling)
		v = ceill(v);
	return v;
}

int main(void)
{
	CHECK(fold("16", 1, 0) == 5.0L);
	CHECK(fold("2.2", 0, 1) == 3.0L);
	CHECK(fold("-3", 1, 0) == -3.0L);
	return check_failures;
}
