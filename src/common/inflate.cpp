/*
 * inflate.cpp: zlib's format (RFC 1950) around deflate's blocks (RFC 1951).
 *
 * A code of up to 10 bits is looked up in one step, a longer one is found bit
 * by bit.  The input is read eight bytes at a time; behind its end come zeros,
 * and having used one is an error, which is looked for once a block.
 */
#include "common/inflate.h"

#include <algorithm>
#include <array>
#include <string.h>

#include "common/bytes.h"

namespace common
{

namespace
{

constexpr uint32_t code_length_max = 15, table_bits = 10;
constexpr uint32_t literal_codes = 288, distance_codes = 32;

struct BitReader {
    const uint8_t *at, *end;
    uint64_t held = 0;
    uint32_t count = 0;  /* of the bits held */
    uint32_t absent = 0; /* ... those that are behind the input's end */

    /* holds 56 bits or more: a match takes 48 */
    void fill()
    {
        if (end - at >= 8) [[likely]] {
            held |= common::vbytes_load_u64(at) << count;
            at += (63 - count) >> 3;
            count |= 56;
            return;
        }
        for (; count < 56; count += 8) {
            if (at < end)
                held |= uint64_t{*at++} << count;
            else
                absent += 8;
        }
    }
    uint32_t peek(uint32_t bits) const
    {
        return static_cast<uint32_t>(held) & ((1u << bits) - 1);
    }
    void drop(uint32_t bits)
    {
        held >>= bits;
        count -= bits;
    }
    uint32_t take(uint32_t bits)
    {
        const uint32_t value = peek(bits);
        drop(bits);
        return value;
    }
    bool is_past_end() const
    {
        return absent > count;
    }
    /* the next whole byte is the next one read */
    void align()
    {
        at -= (count - absent) / 8;
        held = 0;
        count = absent = 0;
    }
};

/* the symbols of a canonical prefix code (RFC 1951, 3.2.2) */
struct PrefixCode {
    struct Entry {
        uint16_t symbol = 0;
        uint8_t length = 0; /* 0: longer than the table's, or no code */
    };
    std::array<Entry, size_t{1} << table_bits> table;
    std::array<uint16_t, code_length_max + 1> counts;
    std::array<uint16_t, literal_codes> symbols; /* by length */

    /* false: more codes than there are, or fewer (but for a single one) */
    bool make(const uint8_t *lengths, uint32_t symbol_count);
    /* the next symbol; false: the bits are no code */
    bool read(BitReader &bits, uint32_t &symbol) const
    {
        const Entry entry = table[bits.peek(table_bits)];
        if (!entry.length) [[unlikely]]
            return read_long(bits, symbol);
        bits.drop(entry.length);
        symbol = entry.symbol;
        return true;
    }
    bool read_long(BitReader &bits, uint32_t &symbol) const;
};

bool PrefixCode::make(const uint8_t *lengths, uint32_t symbol_count)
{
    table = {};
    counts = {};
    for (uint32_t i = 0; i < symbol_count; i++)
        counts[lengths[i]]++;
    counts[0] = 0;
    std::array<uint32_t, code_length_max + 2> next_code{}, next_index{};
    uint32_t used = 0;
    int32_t left = 1;
    for (uint32_t length = 1; length <= code_length_max; length++) {
        left = 2 * left - counts[length];
        if (left < 0)
            return false;
        used += counts[length];
        next_code[length + 1] = (next_code[length] + counts[length]) << 1;
        next_index[length + 1] = used;
    }
    if (left > 0 && used && !(used == 1 && counts[1] == 1))
        return false;
    for (uint32_t symbol = 0; symbol < symbol_count; symbol++) {
        const uint32_t length = lengths[symbol];
        if (!length)
            continue;
        symbols[next_index[length]++] = static_cast<uint16_t>(symbol);
        const uint32_t code = next_code[length]++;
        if (length > table_bits)
            continue;
        /* (a code has its first bit lowest) */
        uint32_t reversed = 0;
        for (uint32_t bit = 0; bit < length; bit++)
            reversed |= (code >> bit & 1) << (length - 1 - bit);
        for (; reversed < table.size(); reversed += 1u << length)
            table[reversed] = {.symbol = static_cast<uint16_t>(symbol),
                               .length = static_cast<uint8_t>(length)};
    }
    return true;
}

bool PrefixCode::read_long(BitReader &bits, uint32_t &symbol) const
{
    uint32_t code = 0, first = 0, index = 0;
    for (uint32_t length = 1; length <= code_length_max; length++) {
        code = code << 1 | bits.take(1);
        first <<= 1;
        const uint32_t count = counts[length];
        if (code < first + count) {
            symbol = symbols[index + code - first];
            return true;
        }
        index += count;
        first += count;
    }
    return false;
}

/* a length's or a distance's least value and how many bits are added to it */
struct Range {
    uint16_t base = 0;
    uint8_t bits = 0;
};

/* RFC 1951, 3.2.5: two groups of codes without more bits, then one bit more in
   each group than in the one before */
template <size_t Count>
consteval std::array<Range, Count> ranges_make(uint32_t base, uint32_t group)
{
    std::array<Range, Count> ranges{};
    for (uint32_t code = 0; code < Count; code++) {
        const uint32_t bits = code < 2 * group ? 0 : code / group - 1;
        ranges[code] = {.base = static_cast<uint16_t>(base),
                        .bits = static_cast<uint8_t>(bits)};
        base += 1u << bits;
    }
    return ranges;
}

constexpr std::array<Range, 29> length_ranges = [] {
    auto ranges = ranges_make<29>(3, 4);
    ranges[28] = {.base = 258, .bits = 0}; /* (the longest has its own code) */
    return ranges;
}();
constexpr std::array<Range, 30> distance_ranges = ranges_make<30>(1, 2);

class Inflater
{
  public:
    Inflater(VspanRange<const uint8_t> from, VspanRange<uint8_t> to)
        : bits{.at = from.begin(), .end = from.end()}, start(to.begin()),
          out(to.begin()), end(to.end())
    {
    }
    bool blocks_read();
    /* what is behind the blocks */
    const uint8_t *rest()
    {
        bits.align();
        return bits.at;
    }

  private:
    bool stored_block_read();
    bool codes_read();
    bool symbols_read();
    void fixed_codes_make();

    BitReader bits;
    const uint8_t *start;
    uint8_t *out, *end;
    PrefixCode literals{}, distances{};
};

bool Inflater::blocks_read()
{
    for (bool is_last = false; !is_last;) {
        bits.fill();
        is_last = bits.take(1) != 0;
        switch (bits.take(2)) {
        case 0:
            if (!stored_block_read())
                return false;
            continue;
        case 1:
            fixed_codes_make();
            break;
        case 2:
            if (!codes_read())
                return false;
            break;
        default:
            return false;
        }
        if (!symbols_read() || bits.is_past_end())
            return false;
    }
    return out == end;
}

bool Inflater::stored_block_read()
{
    if (bits.is_past_end())
        return false;
    bits.align();
    if (bits.end - bits.at < 4)
        return false;
    const uint32_t size = common::vbytes_load_u16(bits.at),
                   inverse = common::vbytes_load_u16(bits.at + 2);
    bits.at += 4;
    if ((size ^ inverse) != 0xffff || bits.end - bits.at < size ||
        end - out < size)
        return false;
    if (size)
        memcpy(out, bits.at, size);
    out += size;
    bits.at += size;
    return true;
}

void Inflater::fixed_codes_make()
{
    std::array<uint8_t, literal_codes> lengths{};
    for (uint32_t i = 0; i < literal_codes; i++)
        lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    (void)literals.make(lengths.data(), literal_codes);
    lengths.fill(5);
    (void)distances.make(lengths.data(), distance_codes);
}

/* the codes of a block, whose lengths are in a code of their own (3.2.7) */
bool Inflater::codes_read()
{
    static constexpr std::array<uint8_t, 19> order = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const uint32_t literal_count = bits.take(5) + 257,
                   distance_count = bits.take(5) + 1,
                   length_count = bits.take(4) + 4;
    if (literal_count > 286 || distance_count > 30)
        return false;
    std::array<uint8_t, literal_codes + distance_codes> lengths{};
    for (uint32_t i = 0; i < length_count; i++) {
        bits.fill();
        lengths[order[i]] = static_cast<uint8_t>(bits.take(3));
    }
    if (!literals.make(lengths.data(), order.size()))
        return false;
    lengths = {};
    const uint32_t total = literal_count + distance_count;
    for (uint32_t i = 0; i < total;) {
        bits.fill();
        uint32_t symbol = 0;
        if (!literals.read(bits, symbol))
            return false;
        if (symbol < 16) {
            lengths[i++] = static_cast<uint8_t>(symbol);
            continue;
        }
        if (symbol == 16 && !i)
            return false;
        const uint8_t repeated = symbol == 16 ? lengths[i - 1] : uint8_t{0};
        const uint32_t times = symbol == 16   ? 3 + bits.take(2)
                               : symbol == 17 ? 3 + bits.take(3)
                                              : 11 + bits.take(7);
        if (times > total - i)
            return false;
        std::fill_n(&lengths[i], times, repeated);
        i += times;
    }
    /* (256 ends the block: there is none without) */
    return lengths[256] && literals.make(lengths.data(), literal_count) &&
           distances.make(&lengths[literal_count], distance_count);
}

bool Inflater::symbols_read()
{
    for (;;) {
        bits.fill();
        uint32_t symbol = 0;
        if (!literals.read(bits, symbol))
            return false;
        if (symbol < 256) {
            if (out == end)
                return false;
            *out++ = static_cast<uint8_t>(symbol);
            continue;
        }
        if (symbol == 256)
            return true;
        symbol -= 257;
        if (symbol >= length_ranges.size())
            return false;
        const uint32_t length =
            length_ranges[symbol].base + bits.take(length_ranges[symbol].bits);
        if (!distances.read(bits, symbol) || symbol >= distance_ranges.size())
            return false;
        const uint32_t distance = distance_ranges[symbol].base +
                                  bits.take(distance_ranges[symbol].bits);
        if (distance > out - start || length > end - out)
            return false;
        const uint8_t *from = out - distance;
        uint8_t *const stop = out + length;
        if (distance >= 8 && end - out >= length + 8) {
            for (uint8_t *to = out; to < stop; to += 8, from += 8)
                memcpy(to, from, 8);
            out = stop;
        } else {
            while (out < stop)
                *out++ = *from++;
        }
    }
}

uint32_t adler32(VspanRange<const uint8_t> bytes)
{
    constexpr uint32_t base = 65521;
    /* (so many that the sums stay below 2^32) */
    constexpr size_t run = 5552;
    uint32_t low = 1, high = 0;
    for (const uint8_t *at = bytes.begin(); at < bytes.end();) {
        const uint8_t *const stop =
            at + std::min(run, static_cast<size_t>(bytes.end() - at));
        for (; at < stop; at++) {
            low += *at;
            high += low;
        }
        low %= base;
        high %= base;
    }
    return high << 16 | low;
}

} // namespace

bool zlib_decompress(VspanRange<const uint8_t> from, VspanRange<uint8_t> to)
{
    /* the method is deflate, the header's check is right, no dictionary */
    if (from.size() < 2 || (from[0] & 0xf) != 8 ||
        (from[0] * 256 + from[1]) % 31 || (from[1] & 0x20))
        return false;
    Inflater inflater({from.begin() + 2, from.end()}, to);
    if (!inflater.blocks_read())
        return false;
    const uint8_t *sum = inflater.rest();
    if (from.end() - sum < 4)
        return false;
    const uint32_t expected = uint32_t{sum[0]} << 24 | uint32_t{sum[1]} << 16 |
                              uint32_t{sum[2]} << 8 | sum[3];
    return adler32({to.begin(), to.end()}) == expected;
}

} // namespace common
