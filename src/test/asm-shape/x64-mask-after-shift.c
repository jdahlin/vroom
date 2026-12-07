/* A mask that keeps every bit a right shift left over is dropped.
 *
 * Why: zlib's crc32_z indexes its tables with each byte of a 64-bit word,
 * (w >> 8*k) & 0xff; for the top byte the and did nothing, five times per
 * 40 bytes of input.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: top: shr
 * WITHOUT: top: and|movz[a-z]*
 */
unsigned top(const unsigned *table, unsigned long w)
{
	return table[(w >> 56) & 0xff];
}
