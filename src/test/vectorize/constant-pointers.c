/*
 * Arrays reached through pointers that cannot change are the arrays themselves, which do not overlap
 * (codegen/unwritten-statics.cpp); through a pointer that does change they may.
 *
 * VECTOR: through_const
 * VECTOR: through_static
 * SCALAR: carried
 */
static struct {
	float a[1024], b[1024], c[1024];
} data;
float *const a = data.a, *const b = data.b;
static float *c = data.c;

void through_const(void)
{
	for (int i = 0; i < 1024; i++) {
		float s = b[i];
		b[i] = a[i] + 1;
		a[i] = s * 2;
	}
}

void through_static(void)
{
	for (int i = 0; i < 1024; i++)
		c[i] = a[i] + b[i];
}

void carried(void)
{
	for (int i = 1; i < 1024; i++)
		c[i] = c[i - 1] * 2 + a[i];
}
