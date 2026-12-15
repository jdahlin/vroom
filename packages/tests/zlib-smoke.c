/* Linked against the vcpkg-built zlib: compress a repetitive buffer, uncompress it, compare. */
#include <stdio.h>
#include <string.h>
#include <zlib.h>

int main(void)
{
    static unsigned char in[100000], packed[110000], out[100000];
    uLongf packed_size = sizeof packed, out_size = sizeof out;

    for (unsigned i = 0; i < sizeof in; i++)
        in[i] = (unsigned char)((i * 7) ^ (i >> 5));
    if (compress2(packed, &packed_size, in, sizeof in, 6) != Z_OK)
        return 1;
    if (uncompress(out, &out_size, packed, packed_size) != Z_OK || out_size != sizeof in || memcmp(in, out, sizeof in))
        return 1;
    printf("zlib %s ok crc=%lx\n", zlibVersion(), crc32(0, in, sizeof in));
    return 0;
}
