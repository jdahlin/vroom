/* A 32-bit shift clears the register's upper half: widening its result to 64 bits
 * unsigned needs no movl of the register to itself.
 *
 * Why: Stockfish's NNUE propagate scales a 32-bit index by a shift and uses it
 * as an address; vcc wrote "shll $6, %edx; movl %edx, %edx" (clang: shll alone).
 *
 * TARGET: x86_64-linux-gnu
 * WITH: shift_index: shl.*
 * NO-TEXT: shift_index: movl\s+%(e\w+), %\1\b
 * NO-TEXT: shift_right_index: movl\s+%(e\w+), %\1\b
 */
unsigned char shift_index(const unsigned char *p, unsigned x)
{
	return p[(unsigned long)(x << 6)];
}

unsigned char shift_right_index(const unsigned char *p, unsigned x)
{
	return p[(unsigned long)(x >> 3)];
}
