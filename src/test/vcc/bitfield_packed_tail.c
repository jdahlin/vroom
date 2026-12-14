/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* A packed record's last bit-field is accessed inside the record (clang's access
   units): a 7-bit tail at bits 72-78 of a 10-byte record reads byte 9, not the
   int-sized unit at bytes 8-11 past the record's end (in VIR: an access across
   two slots, which made the function fall back). */
#include <stdio.h>

struct __attribute__((packed)) rec {
	unsigned lead : 7;
	unsigned long long mid : 65 - 1;
	unsigned tail : 7;
	unsigned char pad;
};

struct __attribute__((packed)) rec10 {
	unsigned char b[9];
	unsigned tail : 7;
};

__attribute__((noinline)) static int run(int k)
{
	struct rec10 a;
	unsigned char after[6];

	for (int i = 0; i < 6; i++)
		after[i] = (unsigned char)(0xa0 + i);
	for (int i = 0; i < 9; i++)
		a.b[i] = (unsigned char)i;
	a.tail = (unsigned)k;
	a.tail += 3;
	int s = a.tail + a.b[8];
	for (int i = 0; i < 6; i++)
		s += after[i];
	return s + (int)sizeof a;
}

int main(void)
{
	struct rec r = {1, 2, 3, 4};

	r.tail += 100;
	printf("%d %u %u\n", run(40), r.tail, r.pad);
	return 0;
}
