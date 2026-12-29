/*
 * A stride that is a value: the vector loop is there for when it is 1.
 *
 * VECTOR: times
 * VECTOR: ahead
 */
void times(float *restrict a, const float *b, int stride, int n)
{
	for (int i = 0; i < n; i++)
		a[i * stride] += b[i];
}

void ahead(float *restrict a, const float *b, int stride, int n)
{
	for (int i = 0; i < n; i += stride)
		a[i] = a[i + stride] + b[i];
}
