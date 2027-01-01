/*
 * SHA-256 (FIPS 180-4), for Mach-O code signatures.
 */
#include <bit>
#include <array>
#include "common/bytes.h"
#include "common/digest.h"
#include <string.h>

namespace common
{

/* ---------------- SHA-256 (FIPS 180-4), for Mach-O code signatures ---------------- */

static std::array<const uint32_t, 64> sha_k = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
    0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#if defined(__ARM_FEATURE_SHA2) && defined(__aarch64__)
#include <arm_neon.h>
/* the SHA-256 instructions of ARMv8: four rounds per step (a hardware block is several times a software one) */
static void sha_block(uint32_t *h, const uint8_t *p)
{
    uint32x4_t s0 = vld1q_u32(h), s1 = vld1q_u32(h + 4);
    const uint32x4_t s0_saved = s0, s1_saved = s1;
    std::array<uint32x4_t, 4> m = {
        vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(p))),
        vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(p + 16))),
        vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(p + 32))),
        vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(p + 48)))};
    for (size_t i = 0; i < 16; i++) {
        if (i >= 4)
            m[i & 3] =
                vsha256su1q_u32(vsha256su0q_u32(m[i & 3], m[(i + 1) & 3]),
                                m[(i + 2) & 3], m[(i + 3) & 3]);
        const uint32x4_t wk = vaddq_u32(m[i & 3], vld1q_u32(&sha_k[4 * i]));
        const uint32x4_t previous = s0;
        s0 = vsha256hq_u32(s0, s1, wk);
        s1 = vsha256h2q_u32(s1, previous, wk);
    }
    vst1q_u32(h, vaddq_u32(s0, s0_saved));
    vst1q_u32(h + 4, vaddq_u32(s1, s1_saved));
}
#else

static void sha_block(uint32_t *h, const uint8_t *p)
{
    std::array<uint32_t, 64> w;
    uint32_t a = 0;
    uint32_t b = 0;
    uint32_t c = 0;
    uint32_t d = 0;
    uint32_t e = 0;
    uint32_t f = 0;
    uint32_t g = 0;
    uint32_t k = 0;
    for (int i = 0; i < 16; i++)
        w[static_cast<size_t>(i)] = static_cast<uint32_t>(p[4 * i]) << 24 |
                                    static_cast<uint32_t>(p[4 * i + 1]) << 16 |
                                    static_cast<uint32_t>(p[4 * i + 2]) << 8 |
                                    p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = std::rotr(w[static_cast<size_t>(i - 15)], 7) ^
                      std::rotr(w[static_cast<size_t>(i - 15)], 18) ^
                      (w[static_cast<size_t>(i - 15)] >> 3);
        uint32_t s1 = std::rotr(w[static_cast<size_t>(i - 2)], 17) ^
                      std::rotr(w[static_cast<size_t>(i - 2)], 19) ^
                      (w[static_cast<size_t>(i - 2)] >> 10);
        w[static_cast<size_t>(i)] = w[static_cast<size_t>(i - 16)] + s0 +
                                    w[static_cast<size_t>(i - 7)] + s1;
    }
    a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6],
    k = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = k +
                      (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) +
                      ((e & f) ^ (~e & g)) + sha_k[static_cast<size_t>(i)] +
                      w[static_cast<size_t>(i)];
        uint32_t t2 = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) +
                      ((a & b) ^ (a & c) ^ (b & c));
        k = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g,
        h[7] += k;
}
#endif

void digest_sha256(const void *data, size_t len, uint8_t *out)
{
    std::array<uint32_t, 8> h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372,
                                 0xa54ff53a, 0x510e527f, 0x9b05688c,
                                 0x1f83d9ab, 0x5be0cd19};
    const auto *p = static_cast<const uint8_t *>(data);
    size_t n = len;
    for (; n >= 64; n -= 64, p += 64)
        sha_block(h.data(), p);
    std::array<uint8_t, 128> t = {0};
    memcpy(t.data(), p, n);
    t[n] = 0x80;
    size_t tl = 0;
    if (n < 56) {
        tl = 64;
    } else {
        tl = 128;
    }
    uint64_t bits = static_cast<uint64_t>(len) * 8;
    common::vbytes_store_u64_be(t.data() + tl - 8, bits);
    sha_block(h.data(), t.data());
    if (tl == 128)
        sha_block(h.data(), t.data() + 64);
    for (int i = 0; i < 8; i++)
        out[4 * i] = static_cast<uint8_t>(h[static_cast<size_t>(i)] >> 24),
                out[4 * i + 1] =
                    static_cast<uint8_t>(h[static_cast<size_t>(i)] >> 16),
                out[4 * i + 2] =
                    static_cast<uint8_t>(h[static_cast<size_t>(i)] >> 8),
                out[4 * i + 3] =
                    static_cast<uint8_t>(h[static_cast<size_t>(i)]);
}

} // namespace common
