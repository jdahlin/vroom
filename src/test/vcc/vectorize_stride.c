/* A loop whose stride is a value runs on vectors when that is 1, and as written when it is not. */
extern void abort(void);

#define N 40
#define LOOPS(NAME, Q)                                                                             \
	__attribute__((noinline)) static void times##NAME(Q int *a, Q int *b, int k, int n)        \
	{                                                                                          \
		for (int i = 0; i < n; i++)                                                        \
			a[i * k] += b[i];                                                          \
	}                                                                                          \
	__attribute__((noinline)) static void ahead##NAME(Q int *a, Q int *b, int k, int n)        \
	{                                                                                          \
		for (int i = 0; i < n; i += k)                                                     \
			a[i] = a[i + k] + b[i];                                                    \
	}                                                                                          \
	__attribute__((noinline)) static void behind##NAME(Q int *a, Q int *b, int k, int n)       \
	{                                                                                          \
		for (int i = 0; i < n; i += k)                                                     \
			a[i + k] = a[i] + b[i] * k;                                                \
	}                                                                                          \
	__attribute__((noinline)) static void column##NAME(Q int *a, Q int *b, int k, int n)       \
	{                                                                                          \
		for (long i = 0; i < n; i++)                                                       \
			a[i] = b[i * (long)k] + (int)i * k + k;                                    \
	}

LOOPS(, )
LOOPS(_scalar, volatile)

int main(void)
{
	static int memory[2][N * 12];

	for (int loop = 0; loop < 4; loop++)
		for (int k = loop == 0 || loop == 3 ? -2 : 1; k < 4; k++)
			for (int n = 0; n < N; n++)
				for (int apart = 0; apart < 12; apart++) {
					for (int s = 0; s < 2; s++) {
						int *a = memory[s] + N * 3, *b = a + (apart < 10 ? apart - 5 : N * 4);
						for (int i = 0; i < N * 12; i++)
							memory[s][i] = i * 7 % 31;
						switch (loop * 2 + s) {
						case 0: times(a, b, k, n); break;
						case 1: times_scalar(a, b, k, n); break;
						case 2: ahead(a, b, k, n); break;
						case 3: ahead_scalar(a, b, k, n); break;
						case 4: behind(a, b, k, n); break;
						case 5: behind_scalar(a, b, k, n); break;
						case 6: column(a, b, k, n); break;
						case 7: column_scalar(a, b, k, n); break;
						}
					}
					for (int i = 0; i < N * 12; i++)
						if (memory[0][i] != memory[1][i])
							abort();
				}
	return 0;
}
