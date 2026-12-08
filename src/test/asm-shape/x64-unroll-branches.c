/* A decoder's inner loop, bounded by its shift's test to three rounds, with a refill call and
 * an early exit inside, is unrolled in full: each byte's shift is a constant.
 *
 * Why: Stockfish reads its network as LEB128 numbers this way; with the loop kept, the shift
 * and the result lived across the refill call in memory and each byte shifted by %cl (clang
 * unrolls it; read_leb_128 was 1.5G cycles of the bench against clang's 1.2G).
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: leb: shll\s+\$7,
 * MATCH: leb: shll\s+\$14,
 * NO-MATCH: leb: sh[lr]\w*\s+%cl
 */
void refill(unsigned char *buf, unsigned n);

void leb(short *out, unsigned long count)
{
	unsigned char buf[64];
	unsigned pos = 64;

	for (unsigned long i = 0; i < count; ++i) {
		short result = 0;
		unsigned long shift = 0;
		do {
			if (pos == 64) {
				refill(buf, 64);
				pos = 0;
			}
			unsigned char byte = buf[pos++];
			result |= (byte & 0x7f) << shift;
			shift += 7;
			if (!(byte & 0x80)) {
				out[i] = result;
				break;
			}
		} while (shift < 16);
	}
}
