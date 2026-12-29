/* Loops over 2-byte integers that compute in 32 bits: each is compiled twice, the second time through
 * volatile accesses, which stay scalar, and has to give the same. */
extern void abort(void);
extern int memcmp(const void *, const void *, unsigned long);
extern void *memcpy(void *, const void *, unsigned long);

#define LOOPS(NAME, Q)                                                                             \
	__attribute__((noinline)) static void train##NAME(Q short *t, Q short *w, int n, int err)  \
	{                                                                                          \
		for (int i = 0; i < n; ++i) {                                                      \
			int wt = w[i] + ((((t[i] * err) >> 16) + 1) >> 1);                         \
			if (wt < -32768)                                                           \
				wt = -32768;                                                       \
			if (wt > 32767)                                                            \
				wt = 32767;                                                        \
			w[i] = wt;                                                                 \
		}                                                                                  \
	}                                                                                          \
	__attribute__((noinline)) static unsigned pairs##NAME(Q short *t, Q short *w, int n)       \
	{                                                                                          \
		unsigned s = 0;                                                                    \
		for (int i = 0; i < n; i += 2)                                                     \
			s += (int)((unsigned)(t[i] * w[i]) + (unsigned)(t[i + 1] * w[i + 1])) >> 8; \
		return s;                                                                          \
	}                                                                                          \
	__attribute__((noinline)) static unsigned crossed##NAME(Q short *t, Q short *w, int n)     \
	{                                                                                          \
		unsigned s = 0;                                                                    \
		for (int i = 0; i < n; i += 2)                                                     \
			s += (unsigned)(t[i + 1] * w[i]) - (unsigned)(t[i] * w[i + 1]);            \
		return s;                                                                          \
	}                                                                                          \
	__attribute__((noinline)) static unsigned sums##NAME(Q short *t, Q unsigned short *w, int n) \
	{                                                                                          \
		unsigned s = 0;                                                                    \
		for (int i = 0; i < n; i++)                                                        \
			s += (unsigned)t[i] * w[i];                                                \
		for (int i = n - 1; i >= 0; i--)                                                   \
			s += (t[i] * t[i]) ^ (unsigned)i;                                          \
		return s;                                                                          \
	}                                                                                          \
	__attribute__((noinline)) static void scaled##NAME(Q short *d, Q short *x, int n, int k)   \
	{                                                                                          \
		for (int i = 0; i < n; i++)                                                        \
			d[i] = (x[i] * k + (x[i] * x[i] >> 3)) >> 5;                               \
	}                                                                                          \
	__attribute__((noinline)) static void down##NAME(Q short *d, Q unsigned short *x, int n, int k) \
	{                                                                                          \
		for (int i = n - 1; i >= 0; i--)                                                   \
			d[i] = (int)((unsigned)x[i] * (unsigned)k) >> 7;                           \
	}                                                                                          \
	__attribute__((noinline)) static float floats##NAME(Q short *x, int n)                     \
	{                                                                                          \
		float s = 0;                                                                       \
		for (int i = 0; i < n; i++)                                                        \
			s += x[i] * 0.5f;                                                          \
		return s;                                                                          \
	}

LOOPS(, )
LOOPS(_scalar, volatile)

static short t[80], w[80], x[80], y[80];

#define SAME(CALL, CALL_SCALAR)                                                                    \
	do {                                                                                       \
		memcpy(x, w, sizeof x);                                                            \
		memcpy(y, w, sizeof y);                                                            \
		CALL;                                                                              \
		CALL_SCALAR;                                                                       \
		if (memcmp(x, y, sizeof x))                                                        \
			abort();                                                                   \
	} while (0)

int main(void)
{
	unsigned r = 1;

	for (int n = 0; n < 70; n++) {
		for (int kind = 0; kind < 5; kind++) {
			int m = n & ~1;
			for (int i = 0; i < 80; i++) {
				r = r * 1103515245 + 12345;
				t[i] = kind == 0 ? -32768 : kind == 1 ? 32767 : (int)(r >> 16);
				w[i] = kind < 3 ? -32768 : (int)(r >> 8);
			}
			int k = (int)(r >> 9) % 60000 - 30000;
			if (pairs(t, w, m) != pairs_scalar(t, w, m) || crossed(t, w, m) != crossed_scalar(t, w, m) ||
			    sums(t, (unsigned short *)w, n) != sums_scalar(t, (unsigned short *)w, n) ||
			    floats(t, n) != floats_scalar(t, n))
				abort();
			SAME(train(t, x, n, k), train_scalar(t, y, n, k));
			SAME(train(x + 1, x, n, k), train_scalar(y + 1, y, n, k)); /* they overlap */
			SAME(train(x, x + 3, n, k), train_scalar(y, y + 3, n, k));
			SAME(scaled(x, t, n, k), scaled_scalar(y, t, n, k));
			SAME(down(x, (unsigned short *)t, n, k), down_scalar(y, (unsigned short *)t, n, k));
		}
	}
	return 0;
}
