/*
 * An invariant load whose address was made in front of the loop from a loaded or returned pointer.
 *
 * Why: such a load is taken out in front of the vector loop, guarded by a check of the ranges.  Its
 * own address may not come from memory that the loop stores to, but a pointer that the loop does not
 * load is no such address: Polybench's gemm, whose arrays come from an allocation, stayed scalar
 * (2.5 times clang's cycles).
 *
 * VECTOR: scale_row
 * VECTOR: scale_allocated
 * SCALAR: scale_through_row
 */
double *allocated(int);

void scale_row(double **rows, const double *b, int n)
{
	double *c = rows[0], *a = rows[1];
	for (int j = 0; j < n; j++)
		c[j] += a[3] * b[j];
}

void scale_allocated(const double *b, int n)
{
	double *c = allocated(0), *a = allocated(1);
	for (int j = 0; j < n; j++)
		c[j] += a[3] * b[j];
}

/* the row itself is read in each round, and the store may change it */
void scale_through_row(long **rows, const long *b, int n)
{
	long *c = rows[0];
	for (int j = 0; j < n; j++)
		c[j] += rows[1][3] + b[j];
}
