/* zlib 1.4's crc32 braid (crc32.c), reduced: crc_braid_table[k][byte], an element of a
 * constant row.  The row was `lea 1024(%table), %r` and an access through %r, one lea per
 * row and a register the loop then spilled; the address-clone pass puts the row's
 * constant last and the lowering makes the three one operand, 1024(%table,%idx,4)
 * (codegen/vir/address-clone.cpp, arch/x64/vir/folds.cpp x64::vir_memory_offset_fold).
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: row: \t\w+\t3072\(%\w+,%\w+,4\)
 * NO-MATCH: row: \tleaq\t\d+\(%\w+\),
 * MATCH: rows: \t\w+\t1024\(%\w+,%\w+,4\)[\s\S]*\t\w+\t2048\(%\w+,%\w+,4\)
 * NO-MATCH: rows: \tleaq\t\d+\(%\w+\),
 */
unsigned row(const unsigned (*t)[256], unsigned long w)
{
	return t[3][(w >> 8) & 0xff];
}

unsigned rows(const unsigned (*t)[256], unsigned long w, unsigned long v)
{
	return t[1][w & 0xff] ^ t[1][v & 0xff] ^ t[2][(w >> 8) & 0xff] ^ t[2][(v >> 8) & 0xff];
}
