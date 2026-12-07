/* A count tested against 0 after its decrement needs no test: sub set the
 * zero flag.
 *
 * Why: zlib's longest_match ends each of its 129M chain steps (level 6) with
 * "sub eax, 1; test eax, eax; je".
 *
 * TARGET: x86_64-linux-gnu
 * WITH: walk: sub
 * NO-INSN: walk: ^test[a-z]* %edx
 */
unsigned walk(const unsigned short *prev, unsigned at, unsigned chain)
{
	do
		at = prev[at & 32767];
	while (at && --chain != 0);
	return at;
}
