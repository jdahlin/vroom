/*
 * ldp and stp: two loads, or two stores, of neighbouring addresses are one record, also with others
 * between them that neither touch the registers nor the memory of the one that moves.  As LLVM's
 * AArch64LoadStoreOptimizer.
 *
 * Runs when the frame is laid out (a64_function_finish): a pair reaches only 63 of its elements, so
 * the offsets must be the last ones.  The second record stays as a nop, which has no code: the
 * debug rows and the prologue's place keep their numbers.
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include <utility>

#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

namespace
{

/* how far behind the first access the second is looked for, in records */
constexpr uint32_t PAIR_WINDOW = 12;
constexpr uint32_t PAIR_CROSSED = 8;

struct Access {
    A64PairKind kind = A64PairKind::X;
    bool is_load = false, is_float = false;
    uint8_t reg = 0, base = 0;
    int64_t offset = 0;
    int64_t size = 0;
};

/* a record between the two */
struct Crossing {
    bool is_store = false;
    uint8_t base = 0;
    int64_t offset = 0, size = 0;

    bool is_apart_from(const Access &a) const
    {
        return base == a.base &&
               (offset + size <= a.offset || a.offset + a.size <= offset);
    }
};

bool is_plain_access(const A64Record &in)
{
    return in.opcode == A64OpLd || in.opcode == A64OpSt ||
           in.opcode == A64OpLdf || in.opcode == A64OpStf;
}

/* in is a load or store that a pair can hold */
bool access_get(const A64Record &in, Access *a)
{
    if (!is_plain_access(in) || in.shift == A64_ACCESS_VOLATILE ||
        (in.rn >= Zr && in.rn != Sp))
        return false;
    a->is_load = in.opcode == A64OpLd || in.opcode == A64OpLdf;
    a->is_float = in.opcode == A64OpLdf || in.opcode == A64OpStf;
    a->reg = in.rd;
    a->base = in.rn;
    a->offset = in.immediate;
    a->size = int64_t{1} << in.size;
    if (a->is_float) {
        if (in.size < 2)
            return false;
        static constexpr std::array<A64PairKind, 3> kinds = {
            A64PairKind::S, A64PairKind::D, A64PairKind::Q};
        a->kind = kinds[in.size - 2u];
        return true;
    }
    if (in.size == 3)
        a->kind = A64PairKind::X;
    else if (in.size == 2 && !in.condition)
        a->kind = A64PairKind::W;
    else if (in.size == 2 && in.condition == 1)
        a->kind = A64PairKind::SignedW;
    else
        return false;
    return true;
}

bool pair_reaches(const Access &a, const Access &b)
{
    if (a.kind != b.kind || a.is_load != b.is_load || a.base != b.base ||
        (a.offset - b.offset != a.size && b.offset - a.offset != a.size))
        return false;
    const int64_t low = std::min(a.offset, b.offset);
    return low % a.size == 0 && low >= -64 * a.size && low <= 63 * a.size;
}

/* what the records between have touched */
struct Between {
    RecordRegisters general;
    uint32_t floats = 0;
    std::array<Crossing, PAIR_CROSSED> crossings{};
    uint32_t crossing_count = 0;

    bool add(const A64Record &in);
    bool is_read_or_written(const Access &a) const
    {
        if (a.is_float)
            return floats >> a.reg & 1;
        return a.reg < Zr && (general.read | general.written) >> a.reg & 1;
    }
    bool is_written(const Access &a) const
    {
        if (a.is_float)
            return floats >> a.reg & 1;
        return a.reg < Zr && general.written >> a.reg & 1;
    }
    bool memory_is_apart(const Access &a) const
    {
        for (uint32_t i = 0; i < crossing_count; i++)
            if ((!a.is_load || crossings[i].is_store) &&
                !crossings[i].is_apart_from(a))
                return false;
        return true;
    }
};

/* whether anything can move past the record */
bool Between::add(const A64Record &in)
{
    if (in.opcode == A64OpNop)
        return !in.condition;
    if (in.opcode == A64OpWord) {
        const auto word = static_cast<uint32_t>(in.immediate);
        const uint32_t group = word >> 25 & 15;
        /* data processing, of general registers or of vectors, and no table of more registers than
           are named */
        if ((group & 7) != 5 && (group & 7) != 7)
            return false;
        if ((word & 0xbf208c00u) == 0x0e000000u)
            return false;
        uint64_t named = 0;
        if (!a64_word_registers(word, &named))
            return false;
        general.read |= named;
        general.written |= named;
        floats |= 1u << (word & 31) | 1u << (word >> 5 & 31) |
                  1u << (word >> 10 & 31) | 1u << (word >> 16 & 31);
        return true;
    }
    if (in.rd == Sp || !a64_record_registers(in, &general))
        return false;
    /* (an immediate or an offset that does not fit is made in x17: obj.cpp) */
    if (is_plain_access(in) ||
        (in.opcode >= A64OpAddi && in.opcode <= A64OpAndsi))
        general.written |= 1ull << RX17;
    switch (in.opcode) {
    case A64OpLdf:
    case A64OpStf:
        floats |= 1u << in.rd;
        [[fallthrough]];
    case A64OpLd:
    case A64OpSt:
        if (in.shift == A64_ACCESS_VOLATILE || crossing_count == PAIR_CROSSED)
            return false;
        crossings[crossing_count++] = {.is_store = in.opcode == A64OpSt ||
                                                   in.opcode == A64OpStf,
                                       .base = in.rn,
                                       .offset = in.immediate,
                                       .size = int64_t{1} << in.size};
        return true;
    case A64OpLdx:
    case A64OpStx:
    case A64OpLdlo:
    case A64OpStlo:
    case A64OpLdp:
    case A64OpStp: {
        if (crossing_count == PAIR_CROSSED)
            return false;
        /* (somewhere) */
        crossings[crossing_count++] = {.is_store = in.opcode == A64OpStx ||
                                                   in.opcode == A64OpStlo ||
                                                   in.opcode == A64OpStp,
                                       .base = A64RegisterFrame};
        if (in.opcode != A64OpLdp && in.opcode != A64OpStp)
            return true;
        const auto kind = static_cast<A64PairKind>(in.shift);
        if (kind == A64PairKind::S || kind == A64PairKind::D ||
            kind == A64PairKind::Q)
            floats |= 1u << in.rd | 1u << in.ra;
        return true;
    }
    case A64OpBrk:
    case A64OpMrs:
    case IMovsp:
        return false;
    default:
        return true;
    }
}

/* the access at first and one behind it become a pair, where there is one */
void access_join(CodegenContext *e, uint32_t first)
{
    Access a;
    if (!access_get(e->records[first], &a) ||
        (a.is_load && !a.is_float && a.reg == a.base))
        return;
    Between between;
    const uint32_t end = std::min(e->record_count, first + PAIR_WINDOW);
    for (uint32_t k = first + 1; k < end; k++) {
        A64Record &in = e->records[k];
        Access b;
        if (access_get(in, &b) && pair_reaches(a, b) &&
            (!a.is_load || a.reg != b.reg)) {
            uint32_t place = first, other = k;
            bool moves = between.memory_is_apart(b);
            if (b.is_load) {
                moves = moves && !between.is_read_or_written(b);
            } else if (!moves || between.is_written(b)) {
                /* (the first store down to the second) */
                moves = between.memory_is_apart(a) && !between.is_written(a);
                std::swap(place, other);
            }
            if (!moves)
                return;
            if (a.offset > b.offset)
                std::swap(a, b);
            uint8_t opcode = A64OpStp;
            if (a.is_load)
                opcode = A64OpLdp;
            e->records[other] = VCC_LITERAL(A64Record, .opcode = A64OpNop);
            e->records[place] = VCC_LITERAL(
                A64Record, .opcode = opcode, .size = 1, .rd = a.reg,
                .rn = a.base, .ra = b.reg,
                .shift = static_cast<uint8_t>(a.kind), .immediate = a.offset);
            return;
        }
        if (!between.add(in) ||
            (a.base < Zr && between.general.written >> a.base & 1))
            return;
    }
}

} // namespace

void a64_accesses_join(CodegenContext *e)
{
    for (uint32_t k = 0; k + 1 < e->record_count; k++)
        access_join(e, k);
}

} // namespace codegen

} // extern "C++"
