/*
 * BLAKE3, for lld's --build-id=sha1/md5 (BLAKE3 truncated to 20/16 bytes,
 * computed over 1 MiB chunks and then over the concatenated chunk hashes):
 * four chunks per NEON lane set on aarch64, plain C elsewhere.
 */
#include "common/bytes.h"
#include <bit>
#include <array>
#include "common/digest.h"
#include "common/fail.h"
#include <string.h>

namespace common
{

static inline uint32_t rd32(const uint8_t *p)
{
    uint32_t v = 0;
    memcpy(&v, p, 4);
    return v;
}

/* ---- BLAKE3 ------------------------------------------------------------- */

static std::array<const uint32_t, 8> b3_iv = {
    0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
    0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
static constexpr int ChunkStart = 1, ChunkEnd = 2, Parent = 4, Root = 8;

/* the quarter round on the words a, b, c and d of the state */
static inline void quarter_round(uint32_t *v, int a, int b, int c, int d,
                                 uint32_t x, uint32_t y)
{
    v[a] += v[b] + x;
    v[d] = std::rotr(v[d] ^ v[a], 16);
    v[c] += v[d];
    v[b] = std::rotr(v[b] ^ v[c], 12);
    v[a] += v[b] + y;
    v[d] = std::rotr(v[d] ^ v[a], 8);
    v[c] += v[d];
    v[b] = std::rotr(v[b] ^ v[c], 7);
}

static void b3compress(const uint32_t *cv, const uint8_t *block, uint64_t ctr,
                       uint32_t blen, uint32_t flags, uint32_t *out)
{
    std::array<uint32_t, 16> m;
    std::array<uint32_t, 16> v;
    for (int i = 0; i < 16; i++)
        m[static_cast<size_t>(i)] = rd32(block + 4 * i);
    for (int i = 0; i < 8; i++)
        v[static_cast<size_t>(i)] = cv[i];
    for (int i = 0; i < 4; i++)
        v[static_cast<size_t>(8 + i)] = b3_iv[static_cast<size_t>(i)];
    v[12] = static_cast<uint32_t>(ctr);
    v[13] = static_cast<uint32_t>(ctr >> 32);
    v[14] = blen;
    v[15] = flags;
    static std::array<const uint8_t, 16> perm = {2, 6,  3,  10, 7, 0,  4,  13,
                                                 1, 11, 12, 5,  9, 14, 15, 8};
    for (int r = 0; r < 7; r++) {
        quarter_round(v.data(), 0, 4, 8, 12, m[0], m[1]);
        quarter_round(v.data(), 1, 5, 9, 13, m[2], m[3]);
        quarter_round(v.data(), 2, 6, 10, 14, m[4], m[5]);
        quarter_round(v.data(), 3, 7, 11, 15, m[6], m[7]);
        quarter_round(v.data(), 0, 5, 10, 15, m[8], m[9]);
        quarter_round(v.data(), 1, 6, 11, 12, m[10], m[11]);
        quarter_round(v.data(), 2, 7, 8, 13, m[12], m[13]);
        quarter_round(v.data(), 3, 4, 9, 14, m[14], m[15]);
        if (r < 6) {
            std::array<uint32_t, 16> t;
            for (int i = 0; i < 16; i++)
                t[static_cast<size_t>(i)] = m[perm[static_cast<size_t>(i)]];
            memcpy(m.data(), t.data(), sizeof t);
        }
    }
    for (int i = 0; i < 8; i++) {
        out[i] = v[static_cast<size_t>(i)] ^ v[static_cast<size_t>(i + 8)];
        out[i + 8] = v[static_cast<size_t>(i + 8)] ^ cv[i];
    }
}

/* Hashes one chunk (<= 1024 bytes); returns its CV, or with root set the root output. */
static void b3chunk(const uint8_t *in, size_t len, uint64_t ctr, int root,
                    uint32_t *out)
{
    std::array<uint32_t, 8> cv;
    memcpy(cv.data(), b3_iv.data(), sizeof cv);
    size_t nblk = 0;
    if (len) {
        nblk = (len + 63) / 64;
    } else {
        nblk = 1;
    }
    for (size_t b = 0; b < nblk; b++) {
        std::array<uint8_t, 64> blk = {0};
        size_t bl = 0;
        if (len - b * 64 < 64) {
            bl = len - b * 64;
        } else {
            bl = 64;
        }
        memcpy(blk.data(), in + b * 64, bl);
        uint32_t fl = (b == 0 ? common::ChunkStart : 0) |
                      (b == nblk - 1 ? common::ChunkEnd : 0);
        if (b == nblk - 1 && root)
            fl |= common::Root;
        b3compress(cv.data(), blk.data(), ctr, static_cast<uint32_t>(bl), fl,
                   out);
        memcpy(cv.data(), out, sizeof cv);
    }
}

static void b3parent(const uint32_t *l, const uint32_t *r, int root,
                     uint32_t *out)
{
    std::array<uint8_t, 64> blk;
    memcpy(blk.data(), l, 32);
    memcpy(blk.data() + 32, r, 32);
    b3compress(b3_iv.data(), blk.data(), 0, 64,
               common::Parent | (root ? common::Root : 0), out);
}

#ifdef __aarch64__
} // namespace common
#include <arm_neon.h>
namespace common
{
} // namespace common
#include <stdlib.h>
namespace common
{

/* Four BLAKE3 compressions side by side, one lane per input (as BLAKE3's
 * blake3_neon.c hash_many): each input is nblocks 64-byte blocks, lane i's
 * counter is ctr + i * inc.  Writes the four 32-byte chaining values. */
static constexpr std::array<std::array<uint8_t, 16>, 7> message_schedule = {{
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8},
    {3, 4, 10, 12, 13, 2, 7, 14, 6, 5, 9, 0, 11, 15, 8, 1},
    {10, 7, 12, 9, 14, 3, 13, 15, 4, 0, 11, 2, 5, 8, 1, 6},
    {12, 13, 9, 11, 15, 10, 14, 8, 7, 2, 5, 3, 0, 1, 6, 4},
    {9, 14, 11, 5, 8, 12, 15, 1, 13, 3, 0, 10, 2, 6, 4, 7},
    {11, 15, 5, 0, 1, 9, 8, 6, 14, 10, 2, 12, 3, 4, 7, 13},
}};
/* x with each lane rotated right by Count bits */
template <int Count> static inline uint32x4_t rotate_right(uint32x4_t x)
{
    if constexpr (Count == 16)
        return vreinterpretq_u32_u16(vrev32q_u16(vreinterpretq_u16_u32(x)));
    return vsriq_n_u32(vshlq_n_u32(x, 32 - Count), x, Count);
}

/* rotate_right<8>; bytes: the table that does it */
static inline uint32x4_t rotate_right_8(uint32x4_t x, uint8x16_t bytes)
{
    return vreinterpretq_u32_u8(vqtbl1q_u8(vreinterpretq_u8_u32(x), bytes));
}

static inline void quarter_round4(uint32x4_t &a, uint32x4_t &b, uint32x4_t &c,
                                  uint32x4_t &d, uint32x4_t x, uint32x4_t y,
                                  uint8x16_t rot8)
{
    a = vaddq_u32(vaddq_u32(a, b), x);
    d = rotate_right<16>(veorq_u32(d, a));
    c = vaddq_u32(c, d);
    b = rotate_right<12>(veorq_u32(b, c));
    a = vaddq_u32(vaddq_u32(a, b), y);
    d = rotate_right_8(veorq_u32(d, a), rot8);
    c = vaddq_u32(c, d);
    b = rotate_right<7>(veorq_u32(b, c));
}

static inline void tr4(uint32x4_t *a, uint32x4_t *b, uint32x4_t *c,
                       uint32x4_t *d)
{
    uint32x4_t t0 = vtrn1q_u32(*a, *b), t1 = vtrn2q_u32(*a, *b);
    uint32x4_t t2 = vtrn1q_u32(*c, *d), t3 = vtrn2q_u32(*c, *d);
    *a = vreinterpretq_u32_u64(
        vtrn1q_u64(vreinterpretq_u64_u32(t0), vreinterpretq_u64_u32(t2)));
    *c = vreinterpretq_u32_u64(
        vtrn2q_u64(vreinterpretq_u64_u32(t0), vreinterpretq_u64_u32(t2)));
    *b = vreinterpretq_u32_u64(
        vtrn1q_u64(vreinterpretq_u64_u32(t1), vreinterpretq_u64_u32(t3)));
    *d = vreinterpretq_u32_u64(
        vtrn2q_u64(vreinterpretq_u64_u32(t1), vreinterpretq_u64_u32(t3)));
}

static void b3hash4(const std::array<const uint8_t *, 4> &in, size_t nblocks,
                    uint64_t ctr, int inc, uint32_t flags, uint32_t fstart,
                    uint32_t fend, uint8_t *out)
{
    static constexpr std::array<uint8_t, 16> r8 = {
        1, 2, 3, 0, 5, 6, 7, 4, 9, 10, 11, 8, 13, 14, 15, 12};
    const uint8x16_t rot8 = vld1q_u8(r8.data());
    std::array<uint32x4_t, 8> h;
    std::array<uint32x4_t, 16> m;
    std::array<uint32x4_t, 16> v;
    for (size_t i = 0; i < 8; i++)
        h[i] = vdupq_n_u32(b3_iv[i]);
    std::array<uint32_t, 4> lo;
    std::array<uint32_t, 4> hi;
    for (size_t i = 0; i < 4; i++) {
        uint64_t c = ctr + (inc ? i : 0);
        lo[i] = static_cast<uint32_t>(c);
        hi[i] = static_cast<uint32_t>(c >> 32);
    }
    uint32x4_t vlo = vld1q_u32(lo.data()), vhi = vld1q_u32(hi.data()),
               vlen = vdupq_n_u32(64);
    for (size_t b = 0; b < nblocks; b++) {
        for (size_t q = 0; q < 4; q++) {
            for (size_t i = 0; i < 4; i++)
                m[4 * q + i] =
                    vreinterpretq_u32_u8(vld1q_u8(in[i] + 64 * b + 16 * q));
            tr4(&m[4 * q], &m[4 * q + 1], &m[4 * q + 2], &m[4 * q + 3]);
        }
        uint32_t f =
            flags | (b == 0 ? fstart : 0) | (b == nblocks - 1 ? fend : 0);
        for (size_t i = 0; i < 8; i++)
            v[i] = h[i];
        for (size_t i = 0; i < 4; i++)
            v[8 + i] = vdupq_n_u32(b3_iv[i]);
        v[12] = vlo;
        v[13] = vhi;
        v[14] = vlen;
        v[15] = vdupq_n_u32(f);
        for (const auto &s : message_schedule) {
            quarter_round4(v[0], v[4], v[8], v[12], m[s[0]], m[s[1]], rot8);
            quarter_round4(v[1], v[5], v[9], v[13], m[s[2]], m[s[3]], rot8);
            quarter_round4(v[2], v[6], v[10], v[14], m[s[4]], m[s[5]], rot8);
            quarter_round4(v[3], v[7], v[11], v[15], m[s[6]], m[s[7]], rot8);
            quarter_round4(v[0], v[5], v[10], v[15], m[s[8]], m[s[9]], rot8);
            quarter_round4(v[1], v[6], v[11], v[12], m[s[10]], m[s[11]], rot8);
            quarter_round4(v[2], v[7], v[8], v[13], m[s[12]], m[s[13]], rot8);
            quarter_round4(v[3], v[4], v[9], v[14], m[s[14]], m[s[15]], rot8);
        }
        for (size_t i = 0; i < 8; i++)
            h[i] = veorq_u32(v[i], v[i + 8]);
    }
    tr4(&h[0], &h[1], &h[2], &h[3]);
    tr4(&h[4], &h[5], &h[6], &h[7]);
    for (size_t i = 0; i < 4; i++) {
        vst1q_u32(common::object_at<uint32_t>(out + 32 * i), h[i]);
        vst1q_u32(common::object_at<uint32_t>(out + 32 * i + 16), h[i + 4]);
    }
}

/* Chunk CVs four at a time, then the tree level by level (pairing adjacent
 * CVs with an odd one carried up gives BLAKE3's left-complete tree). */
void digest_blake3(const void *data, size_t len, uint8_t *out, size_t outlen)
{
    const auto *in = static_cast<const uint8_t *>(data);
    std::array<uint32_t, 16> o;
    if (len <= 1024) {
        b3chunk(in, len, 0, 1, o.data());
        memcpy(out, o.data(), outlen > 32 ? 32 : outlen);
        return;
    }
    const size_t nch = (len - 1) / 1024 + 1;
    std::array<std::array<uint32_t, 8>, 1024> sbuf;
    auto *cv = nch <= sbuf.size() ? sbuf.data()
                                  : static_cast<std::array<uint32_t, 8> *>(
                                        malloc(nch * sizeof(sbuf[0])));
    if (!cv)
        out_of_memory();
    size_t c = 0;
    for (; c + 4 < nch; c += 4) {
        const std::array<const uint8_t *, 4> p = {
            in + c * 1024, in + (c + 1) * 1024, in + (c + 2) * 1024,
            in + (c + 3) * 1024};
        b3hash4(p, 16, c, 1, 0, ChunkStart, ChunkEnd,
                common::object_at<uint8_t>(cv + c));
    }
    for (; c < nch; c++) {
        size_t l = c + 1 < nch ? 1024 : len - c * 1024;
        b3chunk(in + c * 1024, l, c, 0, o.data());
        memcpy(cv[c].data(), o.data(), 32);
    }
    size_t n = nch;
    while (n > 2) {
        size_t np = n / 2, j = 0;
        for (; j + 4 <= np; j += 4) {
            std::array<const uint8_t *, 4> p;
            for (size_t i = 0; i < p.size(); i++)
                p[i] = common::object_at<uint8_t>(cv + 2 * (j + i));
            b3hash4(p, 1, 0, 0, Parent, 0, 0,
                    common::object_at<uint8_t>(cv + j));
        }
        for (; j < np; j++) {
            b3parent(cv[2 * j].data(), cv[2 * j + 1].data(), 0, o.data());
            memcpy(cv[j].data(), o.data(), 32);
        }
        if (n & 1)
            cv[np] = cv[n - 1];
        n = (n + 1) / 2;
    }
    b3parent(cv[0].data(), cv[1].data(), 1, o.data());
    if (cv != sbuf.data())
        free(cv);
    memcpy(out, o.data(), outlen > 32 ? 32 : outlen);
}
#else
void digest_blake3(const void *data, size_t len, uint8_t *out, size_t outlen)
{
    const auto *in = static_cast<const uint8_t *>(data);
    std::array<std::array<uint32_t, 8>, 54> stack;
    std::array<uint32_t, 16> o;
    int sp = 0;
    size_t nch = 0;
    if (len) {
        nch = (len + 1023) / 1024;
    } else {
        nch = 1;
    }
    for (size_t c = 0; c + 1 < nch; c++) {
        b3chunk(in + c * 1024, 1024, c, 0, o.data());
        uint64_t total = c + 1;
        std::array<uint32_t, 8> cv;
        memcpy(cv.data(), o.data(), 32);
        while (!(total & 1)) {
            b3parent(stack[static_cast<size_t>(--sp)].data(), cv.data(), 0,
                     o.data());
            memcpy(cv.data(), o.data(), 32);
            total >>= 1;
        }
        memcpy(stack[static_cast<size_t>(sp++)].data(), cv.data(), 32);
    }
    size_t last = len - (nch - 1) * 1024;
    b3chunk(in + (nch - 1) * 1024, last, nch - 1, sp == 0, o.data());
    while (sp > 0) {
        std::array<uint32_t, 8> cv;
        memcpy(cv.data(), o.data(), 32);
        sp--;
        b3parent(stack[static_cast<size_t>(sp)].data(), cv.data(), sp == 0,
                 o.data());
    }
    std::array<uint8_t, 32> full;
    memcpy(full.data(), o.data(), 32);
    size_t selected = 0;
    if (outlen > 32) {
        selected = 32;
    } else {
        selected = outlen;
    }
    memcpy(out, full.data(), selected);
}
#endif

} // namespace common
