//% skip when=os:emscripten why=prints what only x86-64 has
// The SSE4.2 crc32 builtins (a CRC32C of the low 1, 2, 4 or 8 bytes) print
// what clang's do (bench/vcc-vir-x86.py); on arm64 the program prints nothing.
#include <stdio.h>

#if defined(__x86_64__)
#include <stdint.h>

__attribute__((target("sse4.2"))) static void show(uint32_t seed,
                                                   uint64_t data)
{
    printf("%08x %08x %08x %llx\n",
           __builtin_ia32_crc32qi(seed, static_cast<uint8_t>(data)),
           __builtin_ia32_crc32hi(seed, static_cast<uint16_t>(data)),
           __builtin_ia32_crc32si(seed, static_cast<uint32_t>(data)),
           static_cast<unsigned long long>(
               __builtin_ia32_crc32di(seed, data)));
}
#endif

int main()
{
#if defined(__x86_64__)
    show(0x12345678u, 0x0123456789abcdefull);
    show(0, 0);
    show(0xffffffffu, 0xffffffffffffffffull);
#endif
    return 0;
}
