/*
 * Why: zlib's inflate_fast tests `op & 16` and `op & 64` for every symbol, and vcc emitted
 * `and`, then `test` of the same register, then the branch.  One instruction says it: a test, which writes no
 * register, so that `op` needs no copy where it lives on, and which has the mask of a field without the field's
 * shift.  V8 asks for a bit of a word everywhere: 4,000 copies, shifts and `and`s in ten of its files.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * WITHOUT: branch_on_mask: and\w*
 * WITH: branch_on_mask: testb
 * WITHOUT: value_lives_on: and\w*
 * MATCH: value_lives_on: testb\t\$1, %dil
 * WITHOUT: field: s[ah]r\w*
 * MATCH: field: testl\t\$224, %edi
 * WITHOUT: field_of_low_half: s[ah]r\w*
 * MATCH: two_registers: testq\t%r\w+, %r\w+
 * WITHOUT: two_registers: and\w*
 * MATCH: choice: testb\t\$8, %dil
 * WITHOUT: choice: and\w*
 * the masked value has a reader: no test
 * WITHOUT: value_read: test\w*
 */
void taken(void);
int use(int);

void branch_on_mask(unsigned op)
{
	if (op & 16) {
		taken();
		taken();
	}
}
int value_lives_on(int x)
{
	if (x & 1)
		taken();
	return x;
}
void field(unsigned x)
{
	if ((x >> 5) & 7)
		taken();
}
void field_of_low_half(unsigned long x)
{
	if ((unsigned)(x >> 9) & 1)
		taken();
}
void two_registers(long x, long mask)
{
	if (x & mask)
		taken();
}
int choice(long x)
{
	return (x >> 3) & 1 ? 5 : 9;
}
int value_read(int x)
{
	int masked = x & 0x700;
	if (masked)
		return use(masked);
	return 3;
}
