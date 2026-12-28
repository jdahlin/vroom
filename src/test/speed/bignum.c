/* Of the `speed` suite: arithmetic on 1024-bit numbers in 64-bit words, the carries written as compares: Fibonacci
   numbers by addition and subtraction, and powers by multiplication. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define WORDS 16

typedef struct {
	uint64_t word[WORDS];
} Number;

static uint64_t add(Number *r, const Number *a, const Number *b)
{
	uint64_t carry = 0;
	for (int i = 0; i < WORDS; i++) {
		uint64_t sum = a->word[i] + b->word[i];
		uint64_t total = sum + carry;
		carry = (sum < a->word[i]) | (total < sum);
		r->word[i] = total;
	}
	return carry;
}

static uint64_t subtract(Number *r, const Number *a, const Number *b)
{
	uint64_t borrow = 0;
	for (int i = 0; i < WORDS; i++) {
		uint64_t difference = a->word[i] - b->word[i];
		uint64_t total = difference - borrow;
		borrow = (a->word[i] < b->word[i]) | (difference < borrow);
		r->word[i] = total;
	}
	return borrow;
}

/* the low words of the product */
static void multiply(Number *r, const Number *a, const Number *b)
{
	Number product = {{0}};
	for (int i = 0; i < WORDS; i++) {
		uint64_t carry = 0;
		for (int j = 0; i + j < WORDS; j++) {
			unsigned __int128 p = (unsigned __int128)a->word[i] * b->word[j];
			uint64_t low = (uint64_t)p, high = (uint64_t)(p >> 64);
			low += carry;
			high += low < carry;
			product.word[i + j] += low;
			carry = high + (product.word[i + j] < low);
		}
	}
	*r = product;
}

int main(int argc, char **argv)
{
	if (argc != 2)
		return 2;
	int rounds = atoi(argv[1]);
	Number a = {{0}}, b = {{1}}, power = {{0x9e3779b97f4a7c15u, 3}}, t;
	uint64_t carries = 0;

	for (int round = 0; round < rounds; round++) {
		for (int i = 0; i < 40; i++) {
			carries += add(&t, &a, &b);
			a = b;
			b = t;
		}
		carries += subtract(&t, &power, &a);
		multiply(&power, &t, &b);
		power.word[0] |= 1;
	}
	printf("%llu", (unsigned long long)carries);
	for (int i = 0; i < WORDS; i++)
		printf(" %016llx", (unsigned long long)power.word[i]);
	printf("\n");
	return 0;
}
