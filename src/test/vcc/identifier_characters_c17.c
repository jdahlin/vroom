/* vcc-flags: -std=c17 */
/* a named or delimited universal-character-name (clang's extension) is of an identifier when its character may be */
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
	int \u{e9}t = 3, x\N{LATIN SMALL LETTER E WITH ACUTE} = 4;
	return check(TEXT(aéb), "aéb") + (\u{e9}t != 3) + (x\N{LATIN SMALL LETTER E WITH ACUTE} != 4);
}
