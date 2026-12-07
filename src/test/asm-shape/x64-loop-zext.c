/* zlib 1.4's crc32 braid (crc32.c), reduced: a 32-bit crc carried round a loop and
 * widened each round (crc ^ word, z_word_t).  The value is made by 32-bit operations,
 * which clear the upper half, but through the loop's block parameter the lowering did
 * not know it and widened it again (`movl %r8d, %r8d`); now every value a br passes
 * in counts (arch/x64/vir/folds.cpp, x64_vir_value_upper_half_is_clear).  `last` is
 * crc_word's (z_crc_t)data: eight `>> 8` leave the high half zero
 * (vir::value_leading_zero_bits).
 *
 * TARGET: x86_64-linux-gnu
 * NO-MATCH: braid: \tmovl\t%(e\w\w|r\d+d), %\1\n
 * NO-MATCH: last: \tmovl\t%(e\w\w|r\d+d), %(e\w\w|r\d+d)\n\txorq
 */
unsigned long braid(const unsigned *t, const unsigned long *w, long n)
{
	unsigned c = 0;

	while (n--) {
		unsigned long x = c ^ *w++;

		c = t[x & 0xff] ^ t[256 + ((x >> 8) & 0xff)] ^ (unsigned)(x >> 16);
	}
	return c;
}

unsigned long last(const unsigned *t, unsigned long data, unsigned long word)
{
	for (int k = 0; k < 8; k++)
		data = (data >> 8) ^ t[data & 0xff];
	return (unsigned)data ^ word;
}
