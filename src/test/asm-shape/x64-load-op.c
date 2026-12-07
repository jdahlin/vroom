/* A load used once by the next add, sub, and, or or xor is that instruction's
 * memory operand.
 *
 * Why: zlib's crc32_z xors eight table entries into each of five words per
 * step; vcc loaded each into a register first, 122M of its 748M instructions
 * against clang's 522M.
 *
 * TARGET: x86_64-linux-gnu
 * NO-INSN: braid: ^mov[a-z]* [0-9]*\(
 * WITH: braid: xor
 */
unsigned braid(const unsigned *table, unsigned long a, unsigned long b)
{
	return (unsigned)a ^ (unsigned)b ^ table[a >> 56];
}
