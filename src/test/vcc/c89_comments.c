/* vcc-flags: -std=c89 */
/* C89: the slashes below are a division and a block comment; other "//" are line comments, as clang */
int printf(const char *, ...);

int main(void)
{
	int x = 6 //**/ 2
		;
	const char *s = "//"; // a comment, as in <endian.h> of clang's resource headers
	x += 2 // and here
		- 2;

	printf("%d %s\n", x, s);
	return x != 3;
}
