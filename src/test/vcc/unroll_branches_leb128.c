/* A loop with a call and branches inside, bounded by its counter's test to three rounds
   (vir/pass/unroll-branches.cpp unrolls it in full): Stockfish's LEB128 reader, with a small
   buffer so that the refill falls inside a number, numbers of one, two and three bytes,
   negative ones, and the values read after the loop. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const uint8_t *source;
static uint32_t source_left;

__attribute__((noinline)) static void refill(uint8_t *buf, uint32_t n)
{
	memcpy(buf, source, n);
	source += n;
	source_left -= n;
}

enum { BUF = 5 };

__attribute__((noinline)) static uint32_t read_leb(int16_t *out, size_t count, uint32_t bytes_left)
{
	uint8_t buf[BUF];
	uint32_t buf_pos = BUF;
	size_t shift = 0;

	for (size_t i = 0; i < count; ++i) {
		int16_t result = 0;
		shift = 0;
		do {
			if (buf_pos == BUF) {
				uint32_t n = BUF;
				if (bytes_left < n)
					n = bytes_left;
				refill(buf, n);
				buf_pos = 0;
			}
			uint8_t byte = buf[buf_pos++];
			--bytes_left;
			result |= (byte & 0x7f) << shift;
			shift += 7;
			if ((byte & 0x80) == 0) {
				if (sizeof(int16_t) * 8 <= shift || (byte & 0x40) == 0)
					out[i] = result;
				else
					out[i] = (int16_t)(result | ~((1 << shift) - 1));
				break;
			}
		} while (shift < sizeof(int16_t) * 8);
	}
	return bytes_left * 100 + (uint32_t)shift;
}

static size_t encode(uint8_t *p, int v)
{
	size_t n = 0;
	for (;;) {
		uint8_t byte = v & 0x7f;
		v >>= 7;
		if ((v == 0 && !(byte & 0x40)) || (v == -1 && (byte & 0x40))) {
			p[n++] = byte;
			return n;
		}
		p[n++] = byte | 0x80;
	}
}

int main(void)
{
	static const int values[] = {0, 1, -1, 63, -64, 64, -65, 300, -300, 8191, -8192, 8192, -8193, 32767, -32768, 5, 12345, -12345};
	enum { N = sizeof values / sizeof *values };
	uint8_t bytes[3 * N];
	int16_t out[N];
	size_t length = 0;

	for (int i = 0; i < N; i++)
		length += encode(bytes + length, values[i]);
	source = bytes;
	source_left = (uint32_t)length;
	uint32_t tail = read_leb(out, N, (uint32_t)length);
	for (int i = 0; i < N; i++)
		printf("%d ", out[i]);
	printf("\n%u %u %zu\n", tail, source_left, length);
	return 0;
}
