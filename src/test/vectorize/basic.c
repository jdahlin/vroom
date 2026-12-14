/*
 * `vtest suite vir-vectorize` compiles this at -O3 and reads each function's VIR:
 *   VECTOR: F   F has vector code
 *   SCALAR: F   F has none (the vectorizer must leave it alone)
 *   XFAIL: F    F should have vector code and does not yet; vectorizing it is
 *               an error until the line becomes VECTOR
 *
 * VECTOR: add_one
 * VECTOR: sum
 * SCALAR: prefix_sum
 */
void add_one(int *restrict a, const int *b, int n)
{
	for (int i = 0; i < n; i++)
		a[i] = b[i] + 1;
}

int sum(const int *a, int n)
{
	int s = 0;
	for (int i = 0; i < n; i++)
		s += a[i];
	return s;
}

void prefix_sum(int *a, int n)
{
	for (int i = 1; i < n; i++)
		a[i] += a[i - 1];
}
