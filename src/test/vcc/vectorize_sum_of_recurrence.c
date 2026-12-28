/* a sum whose addend is another value the loop carries, itself no induction
 * (zint's Code 93 check digits): the vectorizer took the sum's update for a
 * part of the other recurrence and read an accumulator it had not made, an
 * internal error */
#include <stdio.h>

static int last;

__attribute__((noinline)) static int alone(int i, int c, int max)
{
	int weight = 1;

	for (; i >= 0; i--) {
		c += weight;
		weight++;
		if (weight > max)
			weight = 1;
	}
	last = weight;
	return c;
}

__attribute__((noinline)) static int weighted(const int *values, int n, int max)
{
	int weight = 1, sum = 0;

	for (int i = 0; i < n; i++) {
		sum += values[i] * weight;
		weight++;
		if (weight == max)
			weight = 1;
	}
	return sum;
}

int main(void)
{
	int values[37];

	for (int i = 0; i < 37; i++)
		values[i] = i * 3 + 1;
	printf("%d %d\n", alone(99, 5, 7), last);
	printf("%d %d\n", alone(-1, 5, 7), last);
	printf("%d %d\n", weighted(values, 37, 21), weighted(values, 3, 16));
	return 0;
}
