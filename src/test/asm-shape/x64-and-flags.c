/*
 * Why: zlib's inflate_fast tests `op & 16` and `op & 64` for every symbol, and vcc emitted
 * `and`, then `test` of the same register, then the branch.  The `and` has set the flags.
 *
 * TARGET: x86_64-linux-gnu
 * WITHOUT: branch_on_mask: test\w*
 * WITH: branch_on_mask: and
 */
void taken(void);

void branch_on_mask(unsigned op)
{
	if (op & 16) {
		taken();
		taken();
	}
}
