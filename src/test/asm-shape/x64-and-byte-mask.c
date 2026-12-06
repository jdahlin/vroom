/* x & 0xff (or 0xffff) with x still needed is one movzx, not a copy and an and.
 *
 * Why: zlib's crc32_z (braided CRC) takes the low byte of five words per step
 * and uses each word again; vcc wrote "mov r12, rsi; and r12, 0xff" where
 * clang writes movzx (crc32 1.12x clang's time).
 *
 * TARGET: x86_64-linux-gnu
 * WITH: byte_index: movz.*
 * WITHOUT: byte_index: and.*
 * WITH: half_index: movz.*
 * WITHOUT: half_index: and.*
 */
unsigned byte_index(const unsigned *table, unsigned long word)
{
	return table[word & 0xff] ^ (unsigned)(word >> 8);
}

unsigned half_index(const unsigned *table, unsigned long word)
{
	return table[word & 0xffff] ^ (unsigned)(word >> 16);
}
