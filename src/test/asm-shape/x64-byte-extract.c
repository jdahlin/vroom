/* zlib 1.4's crc32 braid (crc32.c), reduced: the bytes of a 64-bit word as table indexes.
 * Bits 24-31 were a 64-bit shift and a movzbl; a 32-bit shift clears the bits past them
 * (clang's shrl $24), so the and is nothing.  Bits 8-15 of rax, rcx, rdx or rbx are the
 * high byte register (movzbl %ah, as clang).  arch/x64/vir/folds.cpp
 * x64::vir_shift_is_narrow, arch/x64/vir/instructions.cpp.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: top: \tshrl\t\$24, %e
 * NO-MATCH: top: \tshrq
 * NO-MATCH: top: \tmovzbl
 * MATCH: high: \tmovzbl\t%ah, %e
 */
unsigned top(const unsigned *t, unsigned long w)
{
	return t[(w >> 24) & 0xff];
}

unsigned long word(void);

unsigned high(const unsigned *t)
{
	unsigned long w = word();
	return t[(w >> 8) & 0xff] ^ t[w & 0xff];
}
