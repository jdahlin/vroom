/* lane-shuffles.cpp: a shuffle of two vectors' lanes in whole registers
   (LaneOperations::shuffle, include/codegen/lane-operations.h) */
#include <array>

#include "codegen/lane-operations.h"
#include "codegen/x86-stencil.h"

namespace codegen::gen
{

namespace
{

constexpr uint32_t HALF = 16; /* what most shuffles stay inside */
constexpr uint32_t DWORD = 4;

vir::Type register_type(uint32_t bytes)
{
    if (bytes == 64)
        return vir::Type::I64x8;
    if (bytes == 32)
        return vir::Type::I64x4;
    return vir::Type::I64x2;
}

/* bytes from `at` are one operand's */
bool is_in_one_operand(uint64_t at, uint32_t bytes, uint64_t operand_bytes)
{
    return bytes <= operand_bytes && at + bytes <= 2 * operand_bytes &&
           at / operand_bytes == (at + bytes - 1) / operand_bytes;
}

/* which of the at most two registers begins at base; 2: a third one */
size_t register_of(std::array<uint64_t, 2> &at, uint32_t &used, uint64_t base)
{
    for (uint32_t k = 0; k < used; k++)
        if (at[k] == base)
            return k;
    if (used == at.size())
        return used;
    at[used] = base;
    return used++;
}

/* whether the shuffle exists on zmm registers with AVX-512F alone */
bool is_of_zmm(const X86Shuffle &s)
{
    static constexpr std::array<const char *, 4> interleaves = {
        "punpckldq", "punpckhdq", "punpcklqdq", "punpckhqdq"};
    if (s.steps)
        return false;
    for (const char *name : interleaves) {
        uint32_t code = 0;
        if (x64_operator_named(name, -1, &code) && s.code == code)
            return true;
    }
    uint32_t pairs = 0, dwords = 0;
    const uint32_t control = s.code >> 16 & 0xff;
    return (x64_operator_with_immediate("shufps", control, &pairs) &&
            s.code == pairs) ||
           (x64_unary_operator_with_immediate("pshufd", control, &dwords) &&
            s.code == dwords);
}

} // namespace

bool LaneOperations::plan_run(const ShuffleSource &s, uint64_t at,
                              uint32_t bytes, ShufflePart &part)
{
    int64_t base = -1;
    bool any = true;
    for (uint32_t i = 0; i < bytes; i++) {
        const int32_t from = s.bytes[at + i];
        if (from < 0)
            continue;
        if (any)
            base = int64_t{from} - i;
        any = false;
        if (base < 0 || from != base + i)
            return false;
    }
    if (any) {
        part.kind = ShufflePart::Kind::Any;
        return true;
    }
    part.kind = ShufflePart::Kind::Run;
    part.at[0] = static_cast<uint64_t>(base);
    return is_in_one_operand(part.at[0], bytes, s.operand_bytes);
}

bool LaneOperations::plan_in_lane(const ShuffleSource &s, uint64_t at,
                                  uint32_t bytes, ShufflePart &part)
{
    std::array<int, HALF> map{};
    map.fill(-1);
    part.kind = ShufflePart::Kind::InLane;
    part.registers = 0;
    for (uint32_t i = 0; i < bytes; i++) {
        const int32_t from = s.bytes[at + i];
        if (from < 0)
            continue;
        const auto source = static_cast<uint32_t>(from);
        const uint32_t half = source / HALF * HALF, own = i / HALF * HALF;
        if (half < own)
            return false;
        const size_t k = register_of(part.at, part.registers, half - own);
        if (k >= part.at.size() ||
            !is_in_one_operand(part.at[k], bytes, s.operand_bytes))
            return false;
        const int byte = static_cast<int>(k * HALF + source % HALF);
        int &wanted = map[i % HALF];
        if (wanted >= 0 && wanted != byte)
            return false;
        wanted = byte;
    }
    return x64_shuffle_of(map.data(), &part.in_lane) &&
           (bytes < 64 || is_of_zmm(part.in_lane));
}

bool LaneOperations::plan_permute(const ShuffleSource &s, uint64_t at,
                                  uint32_t bytes, ShufflePart &part)
{
    part.kind = ShufflePart::Kind::Permute;
    part.registers = 0;
    for (uint32_t i = 0; i < bytes; i += DWORD) {
        int32_t dword = -1;
        for (uint32_t k = 0; k < DWORD; k++) {
            const int32_t from = s.bytes[at + i + k];
            if (from < 0)
                continue;
            if (static_cast<uint32_t>(from) % DWORD != k ||
                (dword >= 0 && dword != from - static_cast<int32_t>(k)))
                return false;
            dword = from - static_cast<int32_t>(k);
        }
        if (dword < 0)
            continue;
        const auto source = static_cast<uint32_t>(dword);
        const size_t k =
            register_of(part.at, part.registers, source / bytes * bytes);
        if (k >= part.at.size() ||
            !is_in_one_operand(part.at[k], bytes, s.operand_bytes))
            return false;
        part.table[i / DWORD] =
            static_cast<uint32_t>(k * bytes + source % bytes) / DWORD;
    }
    /* (two ymm registers by a table: AVX512VL's) */
    return part.registers == 1 || bytes == 64;
}

/* s in parts of so many bytes, none of a kind past `most`: their number, 0 if
   one is not such */
uint32_t LaneOperations::plan_parts(const ShuffleSource &s, uint32_t bytes,
                                    ShufflePart::Kind most, ShuffleParts &parts)
{
    uint32_t n = 0;
    for (uint64_t at = 0; at < s.size; at += bytes, n++) {
        ShufflePart run, in_lane, permute;
        if (plan_run(s, at, bytes, run))
            parts[n] = run;
        else if (most >= ShufflePart::Kind::InLane &&
                 plan_in_lane(s, at, bytes, in_lane))
            parts[n] = in_lane;
        else if (most >= ShufflePart::Kind::Permute &&
                 plan_permute(s, at, bytes, permute))
            parts[n] = permute;
        else
            return 0;
    }
    return n;
}

Value LaneOperations::shuffled(const ShufflePart &part, const LaneOperand &x,
                               const LaneOperand &y, uint64_t operand_bytes,
                               uint32_t bytes)
{
    const vir::Type type = register_type(bytes);
    std::array<Value, 2> v;
    uint32_t registers = part.registers;
    if (part.kind == ShufflePart::Kind::Run)
        registers = 1;
    for (uint32_t k = 0; k < registers; k++) {
        const LaneOperand *from = &x;
        uint64_t at = part.at[k];
        if (at >= operand_bytes) {
            from = &y;
            at -= operand_bytes;
        }
        v[k] = load_part(*from, at, bytes);
    }
    if (part.kind == ShufflePart::Kind::Run)
        return v[0];
    if (part.kind == ShufflePart::Kind::Permute) {
        Value table = b.load_vector(b.symbol_address(tables.constant_words(
                                        part.table.data(), bytes / DWORD)),
                                    type, 64);
        if (registers == 2)
            return b.x86_dot(type, vir::VirInsnFlagDotPermi2d, table, v[0],
                             v[1]);
        uint32_t code = 0;
        if (!x64_operator_named("permd", -1, &code))
            return {};
        return b.x86(type, table, v[0], code);
    }
    const X86Shuffle &s = part.in_lane;
    std::array<Value, 2> side;
    const std::array<int, 2> operands = {s.first, s.second};
    for (size_t k = 0; k < side.size(); k++) {
        if (operands[k] < 0) {
            side[k] = side[0];
            continue;
        }
        side[k] = v[static_cast<size_t>(operands[k])];
        for (int step = 0; step < s.steps; step++)
            side[k] = b.x86(type, side[k], side[k],
                            s.before[k][static_cast<size_t>(step)]);
    }
    return b.x86(type, side[0], side[1], s.code);
}

bool LaneOperations::shuffle(const LaneOperand &out, uint32_t lane_bytes,
                             uint32_t count, const int32_t *from,
                             const LaneOperand &x, const LaneOperand &y,
                             uint64_t operand_bytes)
{
    ShuffleSource s;
    s.size = uint64_t{count} * lane_bytes;
    s.operand_bytes = operand_bytes;
    const uint32_t widest = part_bytes(s.size, integer_bytes);
    if (widest < HALF || count > SHUFFLE_LANES_MAX || s.size % widest)
        return false;
    for (uint32_t i = 0; i < s.size; i++) {
        const int32_t lane = from[i / lane_bytes];
        s.bytes[i] = -1;
        if (lane >= 0)
            s.bytes[i] = static_cast<int32_t>(
                static_cast<uint32_t>(lane) * lane_bytes + i % lane_bytes);
    }

    /* a register's worth in one instruction; loads of its halves, joined; a
       table; then narrower shuffles */
    using Kind = ShufflePart::Kind;
    ShuffleParts parts;
    uint32_t bytes = widest;
    uint32_t n = plan_parts(s, bytes, Kind::InLane, parts);
    if (!n && widest > HALF) {
        bytes = widest / 2;
        n = plan_parts(s, bytes, Kind::Run, parts);
    }
    if (!n && widest > HALF) {
        bytes = widest;
        n = plan_parts(s, bytes, Kind::Permute, parts);
    }
    while (!n && bytes > HALF) {
        bytes /= 2;
        n = plan_parts(s, bytes, Kind::InLane, parts);
    }
    if (!n)
        return false;

    std::array<Value, 8 * SHUFFLE_LANES_MAX / HALF> made;
    for (uint32_t k = 0; k < n; k++)
        if (parts[k].kind != ShufflePart::Kind::Any)
            made[k] = shuffled(parts[k], x, y, operand_bytes, bytes);
    /* halves of one register are stored as it: a load of the whole vector
       waits for two stores */
    for (; bytes < widest; bytes *= 2) {
        for (uint32_t k = 0; k < n; k += 2) {
            Value low = made[k], high = made[k + 1];
            if (!low)
                low = high;
            if (!high)
                high = low;
            made[k / 2] = low;
            if (low)
                made[k / 2] = joined(low, high, bytes * 2);
        }
        n /= 2;
    }
    for (uint32_t k = 0; k < n; k++)
        if (made[k])
            store_part(out, uint64_t{k} * bytes, made[k], bytes);
    return true;
}

} // namespace codegen::gen
