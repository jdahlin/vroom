/* Two additions of constants are one.
 *
 * Why: zlib's compress_block indexes dyn_ltree[code + LITERALS + 1], which
 * took two lea for every match.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: sum: lea
 * NO-OPERAND: sum: 256
 */
unsigned sum(unsigned code)
{
	return code + 256 + 1;
}
