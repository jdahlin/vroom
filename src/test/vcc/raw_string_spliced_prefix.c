/* vcc-flags: -std=gnu23 */
/* a line splice between R and the quote: still a raw string, its body as written */
#include <stdio.h>

int main(void)
{
	printf("%s\n", R\
"(x\ny)");
	printf("%s\n", R\
"d(p\
q\t)d" "\x41");
	printf("%d\n", (int)sizeof(LR\
"(\0)"
			    ) == 3 * (int)sizeof(L'a'));
	return 0;
}
