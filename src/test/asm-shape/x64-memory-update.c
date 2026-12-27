/* `x = *p; x op= y; *p = x` with the load and the result used once is one instruction on memory:
 * zlib's `s->strstart++`, `s->lookahead--` and `s->dyn_ltree[lc].Freq++` (the store's address is
 * its own clone of the load's pointer addition: address-clone.cpp, and the array's place in the struct its displacement: row-offsets.cpp).  Read-modify-write is
 * X64OpRmw; a volatile access stays a load and a store.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: bump: \taddl\t\$1, \(%rdi\)
 * MATCH: bump: \tsubq\t\$1, 8\(%rdi\)
 * MATCH: bump: \taddw\t\$3, 16\(%rdi\)
 * NO-MATCH: bump: \tleal
 * MATCH: tally: \taddw\t\$1, 18\(%rdi,%r
 * NO-MATCH: tally: \tmovzwl
 * MATCH: mask: \torl\t%esi, \(%rdi\)
 * MATCH: byte: \taddb\t%sil, \(%rdi\)
 * MATCH: keep: \tmovl\t[^\n]*, %e
 * NO-MATCH: keep: \taddl\t\$1, [^\n]*\(%rdi\)
 */
struct S {
	unsigned a;
	unsigned long b;
	unsigned short c;
	unsigned short f[4];
	volatile unsigned v;
};

void bump(struct S *s)
{
	s->a++;
	s->b--;
	s->c += 3;
}

void tally(struct S *s, int i)
{
	s->f[i]++;
}

void mask(struct S *s, unsigned k)
{
	s->a |= k;
}

void byte(unsigned char *p, unsigned char k)
{
	*p += k;
}

void keep(struct S *s)
{
	s->v++;
}
