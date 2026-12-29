/* A static variable that nothing writes is its initial value; one written in any way is not. */
extern void abort(void);

struct G { float a[8]; int pad; float b[8]; };
static struct G g = {{1, 2}, 0, {3, 4}};
static float *a = g.a, *b = g.b + 1;
static int seven = 7, zero, *null_pointer;
static short negative = -5;
static unsigned char byte = 200;
static double half = 0.5;
static float third = 0.25f;
static _Bool yes = 1;

extern const int declared_first;
static int read_first(void) { return declared_first; }
const int declared_first = 6;
float *const constant_pointer = g.b;
const volatile int constant_volatile = 8;
const double constant_double = 1.5;

static int assigned = 1, added = 1, incremented = 1, decremented = 1, pointed = 1, by_comma = 1;
static int by_asm = 1, by_initializer = 1, by_member_asm = 1;
static int redeclared;
static int redeclared = 4;
static volatile int is_volatile = 1;
static int *holder = &by_initializer;
static int aliased = 1;
extern int other_name __attribute__((alias("aliased")));

__attribute__((noinline)) static void write_all(void)
{
	int unused = 0;
	assigned = 2;
	added += 1;
	++incremented;
	decremented--;
	int *p = &pointed;
	*p = 2;
	(unused, by_comma = 2);
	#if defined __x86_64__
	__asm__("movl $2, %0" : "=m"(by_asm));
#else
	by_asm = 2;
#endif
	#if defined __x86_64__
	__asm__("incl %0" : "+m"(by_member_asm));
#else
	by_member_asm = 2;
#endif
	*holder = 2;
	is_volatile = 2;
	other_name = 2;
}

__attribute__((noinline)) static int counter(void)
{
	static int calls = 10, step = 3;
	calls += step;
	return calls;
}

int main(void)
{
	if (seven != 7 || zero || null_pointer || negative != -5 || byte != 200 || half != 0.5 ||
	    third != 0.25f || !yes || redeclared != 4)
		abort();
	if (a[0] != 1 || a[1] != 2 || b[0] != 4 || a != g.a || b != &g.b[1])
		abort();
	if (read_first() != 6 || *&declared_first != 6 || constant_pointer[1] != 4 || constant_volatile != 8 ||
	    constant_double != 1.5)
		abort();
	for (int i = 0; i < 3; i++) {
		const int local = i * 2;
		static const int fixed = 11;
		if (local != i + i || fixed != 11)
			abort();
	}
	write_all();
	if (assigned != 2 || added != 2 || incremented != 2 || decremented != 0 || pointed != 2 ||
	    by_comma != 2 || by_asm != 2 || by_member_asm != 2 || by_initializer != 2 ||
	    is_volatile != 2 || aliased != 2)
		abort();
	if (counter() != 13 || counter() != 16)
		abort();
	return 0;
}
