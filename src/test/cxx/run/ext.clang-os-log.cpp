//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
/* [ext:clang_builtin_functions] __builtin_os_log_format and _buffer_size: the
   buffer clang writes, byte for byte (test/vcc/builtin_os_log.c's cases), the
   size as a constant expression, and in a template */
#include <stdio.h>
#include <string.h>

static int fails;

static void check(const char *name, const unsigned char *got, unsigned n, const unsigned char *want, unsigned wn)
{
	if (n != wn || memcmp(got, want, n)) {
		printf("FAIL %s:", name);
		for (unsigned i = 0; i < n; i++)
			printf(" %02x", got[i]);
		printf("\n");
		fails++;
	}
}

#define T(fmt, ...) do { \
	static_assert(__builtin_os_log_format_buffer_size(fmt, ##__VA_ARGS__) == sizeof W, ""); \
	unsigned char buf[__builtin_os_log_format_buffer_size(fmt, ##__VA_ARGS__)]; \
	memset(buf, 0xee, sizeof buf); \
	if ((void *)__builtin_os_log_format(buf, fmt, ##__VA_ARGS__) != (void *)buf) fails++; \
	check(fmt, buf, sizeof buf, W, sizeof W); } while (0)

static int calls;
static int side() { return ++calls; }

template <class T> unsigned long bytes(T value)
{
    unsigned char buffer[__builtin_os_log_format_buffer_size("%d %s", value, "")];
    __builtin_os_log_format(buffer, "%d %s", value, "");
    return sizeof buffer * 100 + buffer[3];
}

int main()
{
	const char *s = (const char *)0x1122334455667788ull;
	void *p = (void *)0x0102030405060708ull;
	{ static const unsigned char W[] = {0, 0}; T("hello %%"); }
	{ static const unsigned char W[] = {0, 1, 0, 4, 0x44, 0x33, 0x22, 0x11}; T("%d", 0x11223344); }
	{ static const unsigned char W[] = {0, 2, 0, 8, 1, 0, 0, 0, 0, 0, 0, 0, 0, 4, 2, 0, 0, 0}; T("%lld %hhd", 1ll, (char)2); }
	{ static const unsigned char W[] = {2, 1, 0x20, 8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11}; T("%s", s); }
	{ static const unsigned char W[] = {2, 1, 0x22, 8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11}; T("%{public}s", s); }
	{ static const unsigned char W[] = {3, 1, 0x25, 8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11}; T("%{sensitive, public}s", s); }
	{ static const unsigned char W[] = {1, 1, 1, 4, 7, 0, 0, 0}; T("%{public,private}d", 7); }
	{ static const unsigned char W[] = {2, 2, 0x70, 8, 'a', 'b', 'c', 'd', 0, 0, 0, 0, 0x22, 8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
	  T("%{public, mask.abcd}s", s); }
	{ static const unsigned char W[] = {0, 1, 0, 8, 8, 7, 6, 5, 4, 3, 2, 1}; T("%p", p); }
	{ static const unsigned char W[] = {2, 2, 0x12, 4, 0x10, 0, 0, 0, 0x32, 8, 8, 7, 6, 5, 4, 3, 2, 1}; T("%{public}.16P", p); }
	{ static const unsigned char W[] = {3, 3, 0x10, 4, 3, 0, 0, 0, 0x21, 8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0, 4, 9, 0, 0, 0};
	  T("%{private}.*s %d", 3, s, 9); }
	{ static const unsigned char W[] = {2, 3, 0, 4, 2, 0, 0, 0, 0x10, 4, 3, 0, 0, 0, 0x20, 8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
	  T("%*.*s", 2, 3, s); }
	{ static const unsigned char W[] = {0, 2, 0, 8, 0, 0, 0, 0, 0, 0, 0xf8, 0x3f, 0, 4, 'x', 0, 0, 0}; T("%f %c", 1.5f, 'x'); }
	{ static const unsigned char W[] = {2, 1, 0x60, 0}; T("%m"); }
	{ static const unsigned char W[] = {0, 2, 0, 4, 2, 0, 0, 0, 0, 4, 1, 0, 0, 0}; T("%2$d %1$d", 1, 2); }
	{ static const unsigned char W[] = {0, 1, 0, 4, 1, 0, 0, 0}; T("%d %d", 1); }
	/* an argument without a conversion is not evaluated (clang) */
	{ static const unsigned char W[] = {0, 1, 0, 4, 1, 0, 0, 0}; T("%d", side(), side()); }
	if (calls != 1) { printf("FAIL calls %d\n", calls); fails++; }
	if (bytes(1) != 1804 || bytes(1LL) != 2208 || bytes('a') != 1804) { printf("FAIL template\n"); fails++; }
	printf("%s\n", fails ? "fail" : "ok");
	return fails != 0;
}
