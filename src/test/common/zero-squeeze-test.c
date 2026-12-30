/* Unit test of common/zero-squeeze.h: round trips of every length and density of zeros, and damaged input. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "common/zero-squeeze.h"

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint64_t next(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

int main(void)
{
	static char in[6000], out[6008];

	for (int i = 0; i < 4000; i++) {
		size_t n = i < 64 ? (size_t)i : next() % sizeof in;
		unsigned zeros = (unsigned)(next() % 17); /* of 16 bytes, so many are zero */
		for (size_t k = 0; k < n; k++)
			in[k] = next() % 16 < zeros ? 0 : (char)next();
		common::Buffer b = {};
		common::zero_squeeze(&b, in, n);
		CHECK(!b.failed && b.n <= (n + 7) / 8 * 9);
		memset(out, 0x55, sizeof out);
		CHECK(common::zero_expand(b.p, b.n, out, n) && !memcmp(in, out, n));
		/* too few bytes, or too many */
		if (b.n)
			CHECK(!common::zero_expand(b.p, b.n - 1, out, n));
		CHECK(!common::zero_expand(b.p, b.n, out, n + 8));
		if (n > 8)
			CHECK(!common::zero_expand(b.p, b.n, out, n - 8));
		common::buffer_release(&b);
	}
	/* 3000 zero bytes are a few */
	memset(in, 0, sizeof in);
	common::Buffer b = {};
	common::zero_squeeze(&b, in, 3000);
	CHECK(b.n == 4);
	common::buffer_release(&b);
	return 0;
}
