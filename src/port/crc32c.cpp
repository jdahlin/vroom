/*
 * CRC32C for host string hashes on x86-64 (crc32c.h): the software and the
 * SSE4.2 implementation, chosen once at start-up.  arm64 uses ACLE's
 * instructions and needs no file.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "common/startup.h"
#include "port/crc32c.h"

namespace port
{
#if defined(__x86_64__)
} // namespace port
#include "port/x86native.h"
namespace port
{

static uint32_t crc_byte_soft(uint32_t h, uint8_t b)
{
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): compiled by vcc itself without C++ library headers (bench/vcc-host-dispatch.py)
    static constexpr uint32_t nibble[16] = {
        0x00000000, 0x105ec76f, 0x20bd8ede, 0x30e349b1, 0x417b1dbc, 0x5125dad3,
        0x61c69362, 0x7198540d, 0x82f63b78, 0x92a8fc17, 0xa24bb5a6, 0xb21572c9,
        0xc38d26c4, 0xd3d3e1ab, 0xe330a81a, 0xf36e6f75,
    };
    h ^= b;
    h = (h >> 4) ^ nibble[h & 15];
    return (h >> 4) ^ nibble[h & 15];
}

static uint32_t crc_word_soft(uint32_t h, uint64_t w)
{
    for (int i = 0; i < 8; i++, w >>= 8)
        h = crc_byte_soft(h, static_cast<uint8_t>(w));
    return h;
}

static uint32_t crc_pair_soft(uint32_t h, uint64_t a, uint64_t b)
{
    return crc_word_soft(crc_word_soft(h, a), b);
}

static uint32_t crc_byte_hw(uint32_t h, uint8_t b)
{
    __asm__("crc32b %1, %0" : "+r"(h) : "r"(b));
    return h;
}

static uint32_t crc_word_hw(uint32_t h, uint64_t w)
{
    uint64_t crc = h;
    __asm__("crc32q %1, %0" : "+r"(crc) : "r"(w));
    return static_cast<uint32_t>(crc);
}

static uint32_t crc_pair_hw(uint32_t h, uint64_t a, uint64_t b)
{
    return crc_word_hw(crc_word_hw(h, a), b);
}

/* Safe even if another constructor hashes before our dispatch runs. */
uint32_t (*crc32cb)(uint32_t, uint8_t) = crc_byte_soft;
uint32_t (*crc32cd)(uint32_t, uint64_t) = crc_word_soft;
uint32_t (*crc32c_pair)(uint32_t, uint64_t, uint64_t) = crc_pair_soft;

static void init_host_crc();
static common::AtStartup init_host_crc_startup{init_host_crc};

static void init_host_crc()
{
    const char *cap = getenv("VCC_CRC");
    unsigned eax, ebx, ecx, edx;
    if (cap && !strcmp(cap, "software"))
        return;
#ifdef __FILC__
    return; /* Fil-C runs no inline assembly (cpuid, crc32): the software loop */
#endif
    port::x86_native_host_cpuid(nullptr, 1, 0, &eax, &ebx, &ecx, &edx);
    if (!(ecx & (1u << 20)))
        return;
    port::crc32cb = crc_byte_hw;
    port::crc32cd = crc_word_hw;
    port::crc32c_pair = crc_pair_hw;
}
#endif

} // namespace port
