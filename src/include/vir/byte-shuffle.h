/*
 * What `vshuffle` (SPEC-vir.md 7.5) puts in each byte of its result, and which of those x86-64's
 * SSE2 has an instruction or two for: vir/pass/lane-moves.cpp makes no other, and the x86-64
 * lowering (arch/x64/vir/moves.cpp) writes what byte_shuffle_classify answers.
 */
#ifndef VCC_VIR_BYTE_SHUFFLE_H
#define VCC_VIR_BYTE_SHUFFLE_H

#include <array>
#include <cstdint>

namespace vir
{

/* 0-15: that byte of the first vector, 16-31: of the second, 32: zero */
using ByteShuffle = std::array<uint8_t, 16>;
inline constexpr uint8_t BYTE_SHUFFLE_ZERO = 32;

enum class ByteShuffleKind : uint8_t {
    None,
    ShiftLeft,  /* the first vector `amount` bytes up, zeros below: pslldq */
    ShiftRight, /* ... down, zeros above: psrldq */
    Join, /* 16 bytes from byte `amount` of the two in a row: two shifts and an or */
    UnpackLow, /* the lanes of `amount` bytes of the low halves in turn: punpckl */
    UnpackHigh, /* ... of the high halves */
    Words,    /* 4-byte lanes of the first by the immediate `amount`: pshufd */
    TwoWords, /* two 4-byte lanes of the first, then two of the second: shufps */
    Halves, /* 2-byte lanes, each half its own: pshuflw `amount`, pshufhw `high` */
};

struct ByteShuffleForm {
    ByteShuffleKind kind = ByteShuffleKind::None;
    uint8_t amount = 0, high = 0;
    /* an unpack's two: 0 the first vector, 1 the second, 2 zeros */
    uint8_t first = 0, second = 0;
};

ByteShuffleForm byte_shuffle_classify(const ByteShuffle &from);

} // namespace vir
#endif
