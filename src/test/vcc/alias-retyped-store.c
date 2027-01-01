/* #2057: memory of malloc takes the type of the last store (C11 6.5p6).  A store of the value
   just loaded from the same bytes, but of another type, is not redundant: the loads behind it
   are of its type. */
void *malloc(unsigned long);

static void first(long *p)
{
	p[0] = 1;
}

static long second(long long *p, int i, int j)
{
	p[i] = 2;
	return p[j];
}

static long third(long *p, int j, long value)
{
	p[j] = 3;
	p[j] = value;
	return p[0];
}

__attribute__((noinline)) static long retype(void *p, int i, int j)
{
	first(p);
	long value = second(p, i, j);
	return third(p, j, value);
}

int main(void)
{
	long *p = malloc(16);
	long result = retype(p, 0, 0);

	return !(*p == 2 && result == 2);
}
