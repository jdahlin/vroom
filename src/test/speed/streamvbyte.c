/* The driver of the `speed` suite's StreamVByte: integers of mixed sizes compressed and read back, plain and as
   differences, many times. */
#include "streamvbyte.h"
#include "streamvbytedelta.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT 50000

static uint32_t values[COUNT], sorted[COUNT], back[COUNT];

int main(int argc, char **argv)
{
	if (argc != 2)
		return 2;
	int rounds = atoi(argv[1]);
	uint8_t *packed = malloc(streamvbyte_max_compressedbytes(COUNT));
	uint32_t seed = 1, last = 0;
	size_t bytes = 0;

	for (int i = 0; i < COUNT; i++) {
		seed = seed * 1103515245u + 12345u;
		values[i] = (seed >> 3) >> (seed >> 27);
		last += values[i] & 1023;
		sorted[i] = last;
	}
	for (int round = 0; round < rounds; round++) {
		values[round % COUNT] ^= (uint32_t)round;
		size_t size = streamvbyte_encode(values, COUNT, packed);
		if (streamvbyte_decode(packed, back, COUNT) != size || memcmp(values, back, sizeof(values)))
			return 1;
		bytes += size;
		size = streamvbyte_delta_encode(sorted, COUNT, packed, (uint32_t)round);
		if (streamvbyte_delta_decode(packed, back, COUNT, (uint32_t)round) != size ||
		    memcmp(sorted, back, sizeof(sorted)))
			return 1;
		bytes += size;
	}
	printf("%zu\n", bytes);
	return 0;
}
