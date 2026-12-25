/* vcc-flags: -std=c23 */
/* clang's mathematical notation: U+2202, U+2207 and U+221E are characters of identifiers in C23 */
#include <stdio.h>
#include <string.h>
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define a 1
#define b 2
static int check(const char *is, const char *expected)
{
	if (!strcmp(is, expected))
		return 0;
	printf("FAIL %s, not %s\n", is, expected);
	return 1;
}
int main(void)
{
	int a∂b = 0;
	return check(TEXT(a∂b), "a∂b") + check(TEXT(a∇b), "a∇b") + check(TEXT(a∞b), "a∞b") + a∂b;
}
