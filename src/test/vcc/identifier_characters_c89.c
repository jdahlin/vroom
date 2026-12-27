/* vcc-flags: -std=gnu89 */
/* C89 has no universal-character-names: "\\" is a token of its own, and a before it a macro (clang) */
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
	return check(TEXT(a\u00e9), "1\u00e9") + check(TEXT(aéb), "aéb");
}
