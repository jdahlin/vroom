/* -Wformat on x86-64 Linux: char is signed, wchar_t an int */
//% flags --target=x86_64-linux-gnu
int printf(const char *, ...);
void f(long l, char c, int *p, unsigned *u)
{
	printf("%s\n", 1);
	printf("%d\n", l);
	printf("%ld\n", c);
	printf("%ls\n", p);
	printf("%ls\n", u);
	printf("%C\n", l);
}
