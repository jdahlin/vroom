/* flags: -std=gnu23 */
/* __builtin_dump_struct: a call of the printing function a member, clang's text of each type */
#include <stdio.h>
#include <stdarg.h>

enum E { ONE = 1 };
enum C : char { LETTER = 'q' };
typedef int V4 __attribute__((vector_size(16)));
typedef float F2 __attribute__((ext_vector_type(2)));
union U {
	int i;
	float f;
};
struct Inner {
	short s;
	const char *text;
};
struct All {
	_Bool b;
	char c;
	signed char sc;
	unsigned char uc;
	short s;
	unsigned short us;
	int i;
	unsigned u;
	long l;
	unsigned long ul;
	long long ll;
	unsigned long long ull;
	float f;
	double d;
	long double ld;
	enum E e;
	enum C letter;
	unsigned bits : 3;
	int : 0;
	const char *text;
	struct Inner inner;
	union U both;
	V4 lanes;
	F2 pair;
	struct {
		int x;
		struct {
			int deep;
		} named;
	};
	const int constant;
};

static int printed;
static int show(int tag, const char *format, ...)
{
	va_list list;
	va_start(list, format);
	int n = 0;
	/* (no vectors: only clang's own printf has them) */
	if (__builtin_strstr(format, "%v"))
		n = printf("[%d]%s", tag, format + __builtin_strlen(format) - 1);
	else
		n = vprintf(format, list);
	va_end(list);
	printed++;
	return n;
}

static int once;
static const struct All *next(const struct All *p)
{
	once++;
	return p;
}

/* (more arguments in front of the format than any other builtin has: each
   call evaluates them) */
static int counted;
static int next_count(void)
{
	return counted++;
}
static int show_counts(int a, int b, int c, int d, int e, int f, int g, int h,
		       const char *format, ...)
{
	va_list list;
	va_start(list, format);
	int n = printf("<%d %d %d %d %d %d %d %d>", a, b, c, d, e, f, g, h);
	n += vprintf(format, list);
	va_end(list);
	return n;
}

int main(void)
{
	static const struct All all = {
		1, 'a', -2, 3, -4, 5, -6, 7, -8, 9, -10, 11, 1.5f, 2.5, 3.5L, ONE, LETTER,
		5, "text", {12, "inner"}, {13}, {1, 2, 3, 4}, {1, 2}, {{14}}, 16};
	__builtin_dump_struct(next(&all), show, 7);
	struct Inner in = {1, "x"};
	__builtin_dump_struct(&in, printf);
	__builtin_dump_struct(&all.both, printf);
	/* (one at a time: the order of a call's arguments is not specified) */
	__builtin_dump_struct(&in, show_counts, 1, 2, 3, next_count(), 5, 6, 7, 8);
	__builtin_dump_struct(&in, show_counts, 1, 2, 3, 4, 5, 6, 7,
			      ({ int twice = next_count() * 2; twice; }));
	return once != 1 || printed < 30;
}
