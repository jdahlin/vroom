/* A shift by a variable count happens in the result's register: no copy to the
 * scratch register r11 and back.
 *
 * Why: zlib's inflate_fast keeps its bit buffer in a register and shifts it by
 * a code's length for every symbol; vcc wrote "mov r11, rax; shr r11, cl;
 * mov rax, r11" for it.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: drop_bits: shr.*
 * NO-OPERAND: drop_bits: r11
 */
unsigned long drop_bits(unsigned long *hold, const unsigned char *length, int n)
{
	unsigned long h = *hold;

	for (int i = 0; i < n; i++)
		h >>= length[i];
	return h;
}
