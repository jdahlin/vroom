/* A shift whose count is a byte used again does not copy the count.
 *
 * Why: zlib's inflate_fast shifts its bit buffer by a code's length and then
 * subtracts that length.  The count's zero-extension to 64 bits was a value of
 * its own: "movzx ecx; mov rsi, rcx; mov rdi, rcx; mov rcx, rsi" per symbol
 * (VIR's shift-counts pass).
 *
 * TARGET: x86_64-linux-gnu
 * NO-OPERAND: drop_code: %rcx, %r
 */
unsigned long drop_code(unsigned long hold, const unsigned char *length,
			unsigned *bits)
{
	unsigned n = *length;

	hold >>= n;
	*bits -= n;
	return hold;
}
