/* flags: -std=gnu23 */
/* the builtins that are one expression of others, and the library's functions of a va_list */
int printf(const char *, ...);

__attribute__((noinline)) static int scan(const char *text, const char *format, ...)
{
	__builtin_va_list list;
	__builtin_va_start(list, format);
	int n = __builtin_vsscanf(text, format, list);
	__builtin_va_end(list);
	return n;
}

__attribute__((noinline)) static int print(const char *format, ...)
{
	__builtin_va_list list;
	__builtin_va_start(list, format);
	int n = __builtin_vprintf(format, list);
	__builtin_va_end(list);
	return n;
}

__attribute__((noinline)) static int small(unsigned short s, const char *text)
{
	char copy[8];
	__builtin_assume_dereferenceable(text, 8);
	__builtin_memcpy_inline(copy, text, 8);
	int bad = copy[7] != 'h' || __builtin_char_memchr(text, 'c', 8) != text + 2;
	__builtin_memset_inline(copy, 1, 4);
	if (bad == 7)
		__builtin_verbose_trap("test", "never");
	return bad || copy[3] != 1 || copy[4] != 'e' || __builtin_clzs(s) != 7 ||
	       __builtin_ctzs(s) != 4 || __builtin_canonicalize(1.5) != 1.5 ||
	       __builtin_canonicalizef(s) != 0x110 || __builtin_canonicalizel(2) != 2;
}

int main(void)
{
	int a = 0, b = 0;
	if (scan("12 34", "%d %d", &a, &b) != 2 || a != 12 || b != 34)
		return 1;
	if (print("%s %d\n", "ab", 7) != 5)
		return 2;
	return small(0x110, "abcdefgh") ? 3 : 0;
}
