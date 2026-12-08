/* A call that runs only on some rounds of a loop (not on every path to the back edge) does
 * not put the loop's values in memory: they stay in registers, caller-saved ones too, and are
 * spilled and reloaded around the call only.
 *
 * Why: the allocator took every call in a loop for one made each round, so with more values
 * than callee-saved registers some lived on the stack (loaded and stored every iteration) for a
 * call made once in 4096 rounds; a decoder's refill (Stockfish's read_leb_128), an error path.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: loop: callq\s+refill
 * MATCH: loop: imulq(?:(?!\(%rsp\))[\s\S])*?\bjl\b
 */
void refill(void);

long loop(const unsigned char *p, long n, long a, long b, long c, long d, long e)
{
	long s = 0, t = 1, u = 2;
	for (long i = 0; i < n; i++) {
		if ((i & 4095) == 0)
			refill();
		s += p[i] + a;
		t ^= s + b;
		u += t * c + d + e;
	}
	return s + t + u;
}
