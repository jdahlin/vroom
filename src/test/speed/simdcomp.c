/* The driver of the `speed` suite's simdcomp: blocks of 128 integers packed into every bit width and back with
   SSE2, plain and as differences: long straight runs of vector shifts, ands and ors. */
#include "simdcomp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* (static: the stack's address changes from run to run, and memcmp's instruction count with it) */
static uint32_t in[128], back[128];
static __m128i packed[32];

int main(int argc, char **argv)
{
	if (argc != 2)
		return 2;
	int rounds = atoi(argv[1]);
	uint32_t seed = 1, sum = 0;

	for (int round = 0; round < rounds; round++) {
		for (uint32_t bits = 1; bits <= 32; bits++) {
			uint32_t last = 0;
			for (int i = 0; i < 128; i++) {
				seed = seed * 1103515245u + 12345u;
				in[i] = seed >> (32 - bits);
			}
			for (int repeat = 0; repeat < 8; repeat++) {
				in[repeat] ^= 1;
				simdpackwithoutmask(in, packed, bits);
				simdunpack(packed, back, bits);
				if (memcmp(in, back, sizeof(in)))
					return 1;
			}
			for (int i = 0; i < 128; i++)
				in[i] = last += in[i] >> 8;
			for (int repeat = 0; repeat < 8; repeat++) {
				uint32_t width = simdmaxbitsd1(0, in);
				simdpackwithoutmaskd1(0, in, packed, width);
				simdunpackd1(0, packed, back, width);
				if (memcmp(in, back, sizeof(in)))
					return 1;
				sum = sum * 31 + width + back[127];
			}
		}
	}
	printf("%u\n", sum);
	return 0;
}
