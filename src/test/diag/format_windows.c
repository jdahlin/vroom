/* -Wformat on Windows: Microsoft's length modifiers, wchar_t an unsigned short, size_t a long long */
//% flags --target=x86_64-w64-mingw32
int printf(const char *, ...);
void f(long l, long long ll, unsigned short *w, double d)
{
	printf("%I64d %I32d\n", ll, 1);
	printf("%I64d\n", l);
	printf("%zu\n", l);
	printf("%ls %hs\n", w, "a");
	printf("%Lf %ld\n", d, ll);
}
