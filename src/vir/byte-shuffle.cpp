/* The shuffles of bytes that SSE2 has an instruction or two for (include/vir/byte-shuffle.h). */
#include "vir/byte-shuffle.h"

namespace vir
{

namespace
{

/* the lane of `size` bytes that begins at byte `at` comes whole from one lane: its number;
   64: it does not */
uint32_t lane_from(const ByteShuffle &from, uint32_t at, uint32_t size)
{
    if (from[at] % size || from[at] >= BYTE_SHUFFLE_ZERO)
        return 64;
    for (uint32_t i = 1; i < size; i++)
        if (from[at + i] != from[at] + i)
            return 64;
    return from[at] / size;
}

/* byte `at` of vector `which` (0, 1; 2: zeros) */
uint8_t byte_of(uint32_t which, uint32_t at)
{
    if (which == 2)
        return BYTE_SHUFFLE_ZERO;
    return static_cast<uint8_t>(16 * which + at);
}

bool is_shift_left(const ByteShuffle &from, uint32_t amount)
{
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t want = BYTE_SHUFFLE_ZERO;
        if (i >= amount)
            want = i - amount;
        if (from[i] != want)
            return false;
    }
    return true;
}

bool is_shift_right(const ByteShuffle &from, uint32_t amount)
{
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t want = BYTE_SHUFFLE_ZERO;
        if (i + amount < 16)
            want = i + amount;
        if (from[i] != want)
            return false;
    }
    return true;
}

bool is_join(const ByteShuffle &from)
{
    for (uint32_t i = 0; i < 16; i++)
        if (from[i] != from[0] + i)
            return false;
    return from[0] > 0 && from[0] < 16;
}

bool is_unpack(const ByteShuffle &from, uint32_t size, uint32_t base,
               uint32_t first, uint32_t second)
{
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t which = first;
        if (i / size % 2)
            which = second;
        if (from[i] != byte_of(which, base + i / (2 * size) * size + i % size))
            return false;
    }
    return true;
}

bool unpack_classify(const ByteShuffle &from, ByteShuffleForm *form)
{
    for (uint8_t size = 1; size <= 8; size = static_cast<uint8_t>(2 * size))
        for (uint8_t pair = 0; pair < 9; pair++)
            for (uint32_t base = 0; base < 16; base += 8) {
                form->first = pair / 3;
                form->second = pair % 3;
                if (!is_unpack(from, size, base, form->first, form->second))
                    continue;
                form->kind = ByteShuffleKind::UnpackLow;
                if (base)
                    form->kind = ByteShuffleKind::UnpackHigh;
                form->amount = size;
                return true;
            }
    return false;
}

/* the four 4-byte lanes: out of the first vector, or two of each */
bool words_classify(const ByteShuffle &from, ByteShuffleForm *form)
{
    uint32_t amount = 0, of_second = 0;
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t lane = lane_from(from, 4 * i, 4);
        if (lane >= 8)
            return false;
        amount |= lane % 4 << (2 * i);
        of_second |= lane / 4 << i;
    }
    form->amount = static_cast<uint8_t>(amount);
    form->kind = ByteShuffleKind::Words;
    if (of_second)
        form->kind = ByteShuffleKind::TwoWords;
    return !of_second || of_second == 0xc;
}

bool halves_classify(const ByteShuffle &from, ByteShuffleForm *form)
{
    std::array<uint32_t, 2> amount = {};
    for (uint32_t i = 0; i < 8; i++) {
        const uint32_t lane = lane_from(from, 2 * i, 2);
        if (lane / 4 != i / 4)
            return false;
        amount[i / 4] |= lane % 4 << (2 * (i % 4));
    }
    form->kind = ByteShuffleKind::Halves;
    form->amount = static_cast<uint8_t>(amount[0]);
    form->high = static_cast<uint8_t>(amount[1]);
    return true;
}

} // namespace

ByteShuffleForm byte_shuffle_classify(const ByteShuffle &from)
{
    for (uint8_t amount = 1; amount < 16; amount++) {
        if (is_shift_left(from, amount))
            return {.kind = ByteShuffleKind::ShiftLeft, .amount = amount};
        if (is_shift_right(from, amount))
            return {.kind = ByteShuffleKind::ShiftRight, .amount = amount};
    }
    ByteShuffleForm form;
    if (unpack_classify(from, &form))
        return form;
    form = {};
    if (words_classify(from, &form))
        return form;
    if (is_join(from))
        return {.kind = ByteShuffleKind::Join, .amount = from[0]};
    form = {};
    if (halves_classify(from, &form))
        return form;
    return {};
}

} // namespace vir
