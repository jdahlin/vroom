/*
 * A value from the round before is the last lane of the vector before and the other lanes of this
 * one: that of a variable, or of the element which that round stored.
 *
 * VECTOR: variable
 * VECTOR: stored
 * SCALAR: running_sum
 */
void variable(float *a, const float *b, long n)
{
	float x = 0;

	for (long i = 0; i < n; i++) {
		a[i] = (b[i] + x) * 0.5f;
		x = b[i];
	}
}

void stored(float *restrict a, const float *restrict b, float *restrict c, long n)
{
	for (long i = 0; i < n; i++) {
		a[i + 1] = b[i] + 1;
		c[i] = a[i] * 2;
	}
}

void running_sum(float *a, const float *b, long n)
{
	for (long i = 0; i < n; i++)
		a[i + 1] = a[i] + b[i];
}
