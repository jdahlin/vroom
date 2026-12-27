/*% skip when=os:emscripten why=WebAssembly has no __builtin_setjmp and __builtin_longjmp (clang refuses them) */
/* vcc-noref: clang rejects __builtin_setjmp on arm64 */
/* vcc-skip-vflags: -fno-vir (arm64's direct emitter has no __builtin_setjmp) */
/* __builtin_setjmp/__builtin_longjmp on arm64 (VIR's setjmp and longjmp): the
   buffer holds x29, the resume address and sp; at the resume every register is
   lost, so values live across are kept in the frame, and the callee-saved
   registers are the caller's again at the return. */
extern void abort(void);

static void *buf[5];
static volatile int steps, evals;

static void **once(void)
{
	++evals;
	return buf;
}

__attribute__((noinline)) static void jump(int n)
{
	volatile char space[113];

	space[0] = (char)n;
	if (n)
		jump(n - 1);
	if (space[0] != 0)
		abort();
	__builtin_longjmp(buf, 1);
}

__attribute__((noinline)) static int value(void)
{
	return 42;
}

__attribute__((noinline)) static long live_across(long a, double d)
{
	long b = a * 3;
	double e = d * 2;
	int r = __builtin_setjmp(buf);

	if (!r)
		jump(2);
	return b + (long)e + r;
}

/* (gcc's pr60003) a local changed after the setjmp is seen changed at the resume */
__attribute__((noinline)) static void leave(void)
{
	__builtin_longjmp(buf, 1);
}

__attribute__((noinline)) static int changed(int x)
{
	int a = 0;

	if (__builtin_setjmp(buf) == 0) {
		while (1) {
			a = 1;
			leave();
		}
	}
	if (a == 0)
		return 0;
	return x;
}

static void test(void)
{
	volatile int local = 123;
	int result = value() + __builtin_setjmp(once());

	if (result == 42) {
		++steps;
		jump(3);
	}
	if (result != 43 || local != 123 || steps != 1 || evals != 1)
		abort();
}

int main(void)
{
	register long keep = 77;

	test();
	if (live_across(5, 1.5) != 15 + 3 + 1)
		abort();
	if (changed(5) != 5)
		abort();
	if (keep != 77)
		abort();
	return 0;
}
