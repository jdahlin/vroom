/* vcc-flags: -std=c23 */
/* a file with both a digit separator and an identifier with U+2202, U+2207 or U+221E, the main one and an included one */
#include <stdio.h>
#include <string.h>
#include "identifier_characters_separators.h"
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
int ∂x = 1'000;
int main(void)
{
	int x∞ = 2'0'0;
	if (∂x != 1000 || x∞ != 200 || ∇included != 4000 || strcmp(TEXT(∂x), "∂x") || strcmp(TEXT(1'000), "1'000"))
		return printf("FAIL %d %d %d %s\n", ∂x, x∞, ∇included, TEXT(1'000));
	return 0;
}
