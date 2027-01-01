/*
 * CRC32C of 8-byte words, the hash of the identifier table (port/intern.h).
 * On arm64 it is the instruction; on x86-64 the same names call through
 * pointers chosen once at start-up (crc32c.c: a software loop or SSE4.2), with
 * the polynomial of ACLE, so both hosts give the same hash.  vcrc32c_two(h, a, b)
 * is two words in one step.
 */
#ifndef VCC_PORT_CRC32C_H
#define VCC_PORT_CRC32C_H

namespace port
{
#if defined(__x86_64__) || defined(_M_X64)
} // namespace port
#include <stdint.h>
namespace port
{
extern uint32_t (*crc32cd)(uint32_t, uint64_t);
extern uint32_t (*crc32cb)(uint32_t, uint8_t);
extern uint32_t (*crc32c_pair)(uint32_t, uint64_t, uint64_t);
/* the CPU's instruction where it has one, which start-up chooses, or the
   software loop; the results are the same (vtest host-dispatch) */
void crc32c_select(bool hardware);
#define __crc32cd(h, w) port::crc32cd((h), (w))
#define __crc32cb(h, b) port::crc32cb((h), (b))
#define vcrc32c_two(h, a, b) port::crc32c_pair((h), (a), (b))
#else
} // namespace port
#include <stdint.h>
namespace port
{
/* (not <arm_acle.h>'s: those are static, which no inline function of a C++
   module's interface may use.  GCC takes no target attribute in a module: there
   the assembler is told) */
#ifdef __clang__
#define VCC_TARGET_CRC [[gnu::target("+crc")]]
#define VCC_ASSEMBLER_CRC ""
#else
#define VCC_TARGET_CRC
#define VCC_ASSEMBLER_CRC ".arch_extension crc\n\t"
#endif
VCC_TARGET_CRC inline uint32_t crc32cd(uint32_t h, uint64_t w)
{
    __asm__(VCC_ASSEMBLER_CRC "crc32cx %w0, %w0, %x1" : "+r"(h) : "r"(w));
    return h;
}
VCC_TARGET_CRC inline uint32_t crc32cb(uint32_t h, uint8_t b)
{
    __asm__(VCC_ASSEMBLER_CRC "crc32cb %w0, %w0, %w1" : "+r"(h) : "r"(b));
    return h;
}
#define __crc32cd(h, w) port::crc32cd((h), (w))
#define __crc32cb(h, b) port::crc32cb((h), (b))
/* (the instruction is always there) */
inline void crc32c_select(bool)
{
}
#define vcrc32c_two(h, a, b) port::crc32cd(port::crc32cd((h), (a)), (b))
#endif

} // namespace port
#endif
