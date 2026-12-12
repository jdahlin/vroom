/* Unit test of port/clock.h: the clock does not go back and moves with sleeping. */
#include "check.h"
#include "port/clock.h"
#include "port/fd.h"

int main(void)
{
	double a = port::clock_seconds(), b;

	port::sleep_microseconds(20000);
	b = port::clock_seconds();
	CHECK(b >= a + 0.015 && b < a + 5);
	CHECK(port::clock_seconds() >= b);
	return check_failures;
}
