/* Linked against the vcpkg-built liblzma: encode in memory with the easy encoder, decode, compare. */
#include <lzma.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    static uint8_t in[100000], packed[120000], out[100000];
    size_t packed_pos = 0, in_pos = 0, out_pos = 0;
    uint64_t memlimit = UINT64_MAX;

    for (unsigned i = 0; i < sizeof in; i++)
        in[i] = (uint8_t)((i * 5) ^ (i >> 4));
    if (lzma_easy_buffer_encode(6, LZMA_CHECK_CRC32, 0, in, sizeof in, packed, &packed_pos, sizeof packed) != LZMA_OK)
        return 1;
    if (lzma_stream_buffer_decode(&memlimit, 0, 0, packed, &in_pos, packed_pos, out, &out_pos, sizeof out) != LZMA_OK ||
        out_pos != sizeof in || memcmp(in, out, sizeof in))
        return 1;
    printf("lzma ok packed=%zu\n", packed_pos);
    return 0;
}
