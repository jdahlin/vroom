/* Loops that take a value from the round before, in a variable or from an element that round stored:
 * each is compiled twice, the second time through volatile accesses, which stay scalar, and has to
 * give the same wherever its arrays overlap. */
extern void abort(void);
extern int memcmp(const void *, const void *, unsigned long);

#define NOINLINE __attribute__((noinline))
#define LOOPS(NAME, T, Q)                                                                           \
	NOINLINE static void one_back_##NAME(Q T *a, Q T *b, Q T *c, long n)                        \
	{                                                                                           \
		T x = b[n];                                                                         \
		for (long i = 0; i < n; i++) {                                                      \
			a[i] = (b[i] + x) * 3;                                                      \
			x = b[i];                                                                   \
		}                                                                                   \
		c[n] = x;                                                                           \
	}                                                                                           \
	NOINLINE static void two_back_##NAME(Q T *a, Q T *b, Q T *c, long n)                        \
	{                                                                                           \
		T x = b[n], y = a[n];                                                               \
		for (long i = 0; i < n; i++) {                                                      \
			a[i] = b[i] + x * 2 - y;                                                    \
			y = x;                                                                      \
			x = b[i];                                                                   \
		}                                                                                   \
		c[n] = x - y;                                                                       \
	}                                                                                           \
	NOINLINE static void stored_##NAME(Q T *a, Q T *b, Q T *c, long n)                          \
	{                                                                                           \
		for (long i = 0; i < n; i++) {                                                      \
			c[i] = a[i] - 1;                                                            \
			a[i + 1] = b[i] * 2;                                                        \
		}                                                                                   \
	}                                                                                           \
	NOINLINE static void stored_down_##NAME(Q T *a, Q T *b, Q T *c, long n)                     \
	{                                                                                           \
		for (long i = n; i > 0; i--) {                                                      \
			a[i - 1] = b[i] + 3;                                                        \
			c[i] = a[i] * b[i];                                                         \
		}                                                                                   \
	}                                                                                           \
	NOINLINE static void running_sum_##NAME(Q T *a, Q T *b, Q T *c, long n)                     \
	{                                                                                           \
		for (long i = 0; i < n; i++)                                                        \
			a[i + 1] = a[i] + b[i];                                                     \
		c[0] = a[n];                                                                        \
	}

LOOPS(float, float, )
LOOPS(float_scalar, float, volatile)
LOOPS(int, unsigned, )
LOOPS(int_scalar, unsigned, volatile)
LOOPS(double, double, )
LOOPS(double_scalar, double, volatile)

#define COMPARE(NAME, T)                                                                            \
	static T memory_##NAME[2][160];                                                             \
	typedef void function_##NAME(T *, T *, T *, long);                                          \
	NOINLINE static void compare_##NAME(void)                                                   \
	{                                                                                           \
		static function_##NAME *const loops[][2] = {                                        \
			{one_back_##NAME, (function_##NAME *)one_back_##NAME##_scalar},             \
			{two_back_##NAME, (function_##NAME *)two_back_##NAME##_scalar},             \
			{stored_##NAME, (function_##NAME *)stored_##NAME##_scalar},                 \
			{stored_down_##NAME, (function_##NAME *)stored_down_##NAME##_scalar},       \
			{running_sum_##NAME, (function_##NAME *)running_sum_##NAME##_scalar}};      \
		for (int loop = 0; loop < 5; loop++)                                                \
			for (int n = 0; n < 24; n++)                                                \
				for (int b = 0; b < 22; b++)                                        \
					for (int c = 0; c < 22; c += 3) {                           \
						for (int k = 0; k < 2; k++) {                       \
							T *m = memory_##NAME[k];                    \
							for (int i = 0; i < 160; i++)               \
								m[i] = (i * 37 + loop) % 19;        \
							T *a = m + 10;                              \
							loops[loop][k](a, a + (b < 21 ? b - 10 : 40), \
								       a + (c < 21 ? c - 10 : 80), n); \
						}                                                   \
						if (memcmp(memory_##NAME[0], memory_##NAME[1],      \
							   sizeof memory_##NAME[0]))                \
							abort();                                    \
					}                                                           \
	}

COMPARE(float, float)
COMPARE(int, unsigned)
COMPARE(double, double)

/* arrays known to be apart: another store writes the element between the store and the read of it */
static int a[80], b[80], c[80];

NOINLINE static void stored_twice(int n)
{
	for (long i = 0; i < n; i++) {
		a[i + 1] = b[i] + 3;
		a[i] = c[i];
		c[i] = a[i] * b[i];
	}
}

NOINLINE static void read_twice(int n)
{
	for (long i = 0; i < n; i++) {
		a[i + 1] = b[i] + 3;
		c[i] = a[i] * 2;
		b[i] = a[i] - c[i];
	}
}

int main(void)
{
	compare_float();
	compare_int();
	compare_double();
	for (int n = 0; n < 70; n++) {
		int x[3][80];
		for (int i = 0; i < 80; i++)
			x[0][i] = a[i] = i * 3, x[1][i] = b[i] = i ^ 5, x[2][i] = c[i] = 100 - i;
		stored_twice(n);
		for (volatile int i = 0; i < n; i++) {
			x[0][i + 1] = x[1][i] + 3;
			x[0][i] = x[2][i];
			x[2][i] = x[0][i] * x[1][i];
		}
		if (memcmp(a, x[0], sizeof a) || memcmp(b, x[1], sizeof b) || memcmp(c, x[2], sizeof c))
			abort();
		read_twice(n);
		for (volatile int i = 0; i < n; i++) {
			x[0][i + 1] = x[1][i] + 3;
			x[2][i] = x[0][i] * 2;
			x[1][i] = x[0][i] - x[2][i];
		}
		if (memcmp(a, x[0], sizeof a) || memcmp(b, x[1], sizeof b) || memcmp(c, x[2], sizeof c))
			abort();
	}
	return 0;
}
