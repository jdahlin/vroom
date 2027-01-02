/* lane-operations.cpp: vector operators as WebAssembly's SIMD instructions
   (include/codegen/lane-operations.h) */
#include <algorithm>
#include <array>
#include <bit>

#include "arch/wasm/vector-operators.h"
#include "common/fail.h"
#include "codegen/lane-operations.h"

namespace codegen::gen
{

namespace
{
constexpr vir::Type any_lanes = vir::Type::I64x2;

const char *shape_of(Scalar s)
{
    if (s == Scalar::F32)
        return "f32x4";
    if (s == Scalar::F64)
        return "f64x2";
    static constexpr std::array<const char *, 4> names = {"i8x16", "i16x8",
                                                          "i32x4", "i64x2"};
    return names[static_cast<size_t>(std::countr_zero(scalar_size(s)))];
}

uint32_t align_at(uint32_t align, uint64_t offset)
{
    if (!offset)
        return align;
    return std::min(align, uint32_t{1} << std::countr_zero(offset));
}

/* the bytes of each part of a vector of `size`; 0: it is not made of such */
uint32_t part_of(uint64_t size)
{
    if (size && size % 16 == 0)
        return 16;
    if (size == 4 || size == 8)
        return static_cast<uint32_t>(size);
    return 0;
}

/* the instruction's name with the sign it has for integer lanes */
const char *by_sign(Scalar s, const char *is_signed, const char *is_unsigned)
{
    if (scalar_is_signed(s))
        return is_signed;
    return is_unsigned;
}
} // namespace

Value WasmLaneOperations::instruction(const char *shape, const char *operation,
                                      Value x, Value y, vir::Type type,
                                      uint32_t lane)
{
    const uint32_t at = ::wasm::vector_operator_find(shape, operation);

    if (at == ::wasm::vector_operator_none)
        VBUG("no such instruction in arch/wasm/vector-operators.h");
    return b.wasm(type, x, y, ::wasm::vector_operator_code(at, lane));
}

Value WasmLaneOperations::load_part(const LaneOperand &x, uint64_t at,
                                    uint32_t bytes)
{
    Value address = x.address;
    if (at)
        address = b.offset(address, static_cast<int64_t>(at));
    const uint32_t align = align_at(x.align, at);
    if (bytes == 16)
        return b.load_vector(address, any_lanes, align);
    /* (the rest is unspecified) */
    vir::Type type = vir::Type::I64x2;
    Scalar whole = Scalar::U64;
    if (bytes == 4) {
        type = vir::Type::I32x4;
        whole = Scalar::U32;
    }
    return b.bitcast(b.splat_lanes(type, b.load({.address = address,
                                                 .scalar = whole,
                                                 .align = align})),
                     any_lanes);
}

void WasmLaneOperations::store_part(const LaneOperand &out, uint64_t at,
                                    Value v, uint32_t bytes)
{
    Value address = out.address;
    if (at)
        address = b.offset(address, static_cast<int64_t>(at));
    const uint32_t align = align_at(out.align, at);
    if (bytes == 16)
        b.store_vector(address, v, align);
    else if (bytes == 8)
        b.store(
            {.address = address, .scalar = Scalar::U64, .align = align},
            b.extract_lane(vir::Type::I64, b.bitcast(v, vir::Type::I64x2), 0));
    else
        b.store(
            {.address = address, .scalar = Scalar::U32, .align = align},
            b.extract_lane(vir::Type::I32, b.bitcast(v, vir::Type::I32x4), 0));
}

Value WasmLaneOperations::every_lane(Value v, Scalar s)
{
    vir::Type type = vir::Type::I64x2;

    if (s == Scalar::F32)
        type = vir::Type::F32x4;
    else if (s == Scalar::F64)
        type = vir::Type::F64x2;
    else if (scalar_size(s) == 4)
        type = vir::Type::I32x4;
    else if (scalar_size(s) == 2)
        type = vir::Type::I16x8;
    else if (scalar_size(s) == 1)
        return instruction("i8x16", "splat", v, v);
    return b.bitcast(b.splat_lanes(type, v), any_lanes);
}

Value WasmLaneOperations::operand(const LaneOperand &x, Scalar s, uint64_t at,
                                  uint32_t bytes)
{
    if (x.every)
        return every_lane(x.every, s);
    return load_part(x, at, bytes);
}

bool WasmLaneOperations::apply(const LaneOperand &out, const char *operation,
                               Scalar s, uint64_t count, const LaneOperand &x,
                               const LaneOperand *y)
{
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_of(size);

    if (!bytes)
        return false;
    for (uint64_t at = 0; at < size; at += bytes) {
        const Value first = operand(x, s, at, bytes);
        Value second = first;

        if (y)
            second = operand(*y, s, at, bytes);
        store_part(out, at, instruction(shape_of(s), operation, first, second),
                   bytes);
    }
    return true;
}

/* each byte's product, from two of eight 16-bit ones */
Value WasmLaneOperations::multiply_bytes(Value x, Value y)
{
    return cut(instruction("i16x8", "extmul_low_i8x16_u", x, y),
               instruction("i16x8", "extmul_high_i8x16_u", x, y), 2);
}

bool WasmLaneOperations::binary(const LaneOperand &out, Binary o, Scalar s,
                                uint64_t count, const LaneOperand &x,
                                const LaneOperand &y)
{
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_of(size);

    if (!bytes)
        return false;
    switch (o) {
    case Binary::Add:
        return apply(out, "add", s, count, x, &y);
    case Binary::Sub:
        return apply(out, "sub", s, count, x, &y);
    case Binary::Mul:
        if (scalar_size(s) > 1)
            return apply(out, "mul", s, count, x, &y);
        for (uint64_t at = 0; at < size; at += bytes)
            store_part(out, at,
                       multiply_bytes(operand(x, s, at, bytes),
                                      operand(y, s, at, bytes)),
                       bytes);
        return true;
    case Binary::Div:
        return scalar_is_float(s) && apply(out, "div", s, count, x, &y);
    case Binary::And:
    case Binary::Or:
    case Binary::Xor: {
        const char *operation = "and";
        if (o == Binary::Or)
            operation = "or";
        else if (o == Binary::Xor)
            operation = "xor";
        for (uint64_t at = 0; at < size; at += bytes)
            store_part(out, at,
                       instruction("v128", operation, operand(x, s, at, bytes),
                                   operand(y, s, at, bytes)),
                       bytes);
        return true;
    }
    case Binary::Shl:
    case Binary::Shr: {
        /* (the instructions shift every lane by one count) */
        if (scalar_is_float(s) || !y.every)
            return false;
        const char *operation = "shl";
        if (o == Binary::Shr)
            operation = by_sign(s, "shr_s", "shr_u");
        for (uint64_t at = 0; at < size; at += bytes)
            store_part(out, at,
                       instruction(shape_of(s), operation,
                                   operand(x, s, at, bytes), y.every),
                       bytes);
        return true;
    }
    default:
        return false;
    }
}

bool WasmLaneOperations::compare(const LaneOperand &out, Compare c, Scalar s,
                                 uint64_t count, const LaneOperand &x,
                                 const LaneOperand &y)
{
    static constexpr std::array<const char *, 6> floats = {"eq", "ne", "lt",
                                                           "le", "gt", "ge"};
    static constexpr std::array<const char *, 6> of_signed = {
        "eq", "ne", "lt_s", "le_s", "gt_s", "ge_s"};
    static constexpr std::array<const char *, 6> of_unsigned = {
        "eq", "ne", "lt_u", "le_u", "gt_u", "ge_u"};
    size_t at = 0;
    switch (c) {
    case Compare::Eq:
        break;
    case Compare::Ne:
        at = 1;
        break;
    case Compare::Lt:
        at = 2;
        break;
    case Compare::Le:
        at = 3;
        break;
    case Compare::Gt:
        at = 4;
        break;
    case Compare::Ge:
        at = 5;
        break;
    }
    if (scalar_is_float(s))
        return apply(out, floats[at], s, count, x, &y);
    /* (i64x2 has the signed orders alone) */
    if (scalar_size(s) < 8 || at < 2 || scalar_is_signed(s))
        return apply(out, by_sign(s, of_signed[at], of_unsigned[at]), s, count,
                     x, &y);
    const uint64_t size = count * 8;
    const uint32_t bytes = part_of(size);
    if (!bytes)
        return false;
    const Value sign =
        every_lane(b.integer(vir::Type::I64, INT64_MIN), Scalar::I64);
    for (uint64_t offset = 0; offset < size; offset += bytes) {
        std::array<Value, 2> v = {operand(x, s, offset, bytes),
                                  operand(y, s, offset, bytes)};
        for (Value &one : v)
            one = instruction("v128", "xor", one, sign);
        store_part(out, offset, instruction("i64x2", of_signed[at], v[0], v[1]),
                   bytes);
    }
    return true;
}

bool WasmLaneOperations::negate(const LaneOperand &out, Scalar s,
                                uint64_t count, const LaneOperand &x)
{
    return apply(out, "neg", s, count, x, nullptr);
}

bool WasmLaneOperations::complement(const LaneOperand &out, Scalar s,
                                    uint64_t count, const LaneOperand &x)
{
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_of(size);

    if (!bytes)
        return false;
    for (uint64_t at = 0; at < size; at += bytes) {
        const Value v = operand(x, s, at, bytes);

        store_part(out, at, instruction("v128", "not", v, v), bytes);
    }
    return true;
}

bool WasmLaneOperations::splat(const LaneOperand &out, Scalar s, uint64_t count,
                               Value v)
{
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_of(size);

    if (!bytes)
        return false;
    const Value all = every_lane(v, s);
    for (uint64_t at = 0; at < size; at += bytes)
        store_part(out, at, all, bytes);
    return true;
}

/* the lesser or greater lane as the C library's fmin and fmax choose: the
   number when the other is a NaN */
bool WasmLaneOperations::chosen(const LaneOperand &out, bool larger, Scalar s,
                                uint64_t count, const LaneOperand &x,
                                const LaneOperand &y)
{
    if (!scalar_is_float(s)) {
        const char *operation = by_sign(s, "min_s", "min_u");
        if (larger)
            operation = by_sign(s, "max_s", "max_u");
        return scalar_size(s) < 8 && apply(out, operation, s, count, x, &y);
    }
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_of(size);
    const char *wins = "lt";
    if (larger)
        wins = "gt";
    if (!bytes)
        return false;
    for (uint64_t at = 0; at < size; at += bytes) {
        const Value first = operand(x, s, at, bytes),
                    second = operand(y, s, at, bytes);
        const Value chooses = instruction(
            "v128", "or", instruction(shape_of(s), wins, first, second),
            instruction(shape_of(s), "ne", second, second));
        store_part(out, at, b.bit_select(any_lanes, chooses, first, second),
                   bytes);
    }
    return true;
}

bool WasmLaneOperations::least(const LaneOperand &out, Scalar s, uint64_t count,
                               const LaneOperand &x, const LaneOperand &y)
{
    return chosen(out, false, s, count, x, y);
}

bool WasmLaneOperations::greatest(const LaneOperand &out, Scalar s,
                                  uint64_t count, const LaneOperand &x,
                                  const LaneOperand &y)
{
    return chosen(out, true, s, count, x, y);
}

bool WasmLaneOperations::magnitude(const LaneOperand &out, Scalar s,
                                   uint64_t count, const LaneOperand &x)
{
    return (scalar_is_float(s) || scalar_is_signed(s)) &&
           apply(out, "abs", s, count, x, nullptr);
}

bool WasmLaneOperations::saturated(const LaneOperand &out, bool subtract,
                                   Scalar s, uint64_t count,
                                   const LaneOperand &x, const LaneOperand &y)
{
    if (scalar_size(s) > 2)
        return false;
    const char *operation = by_sign(s, "add_sat_s", "add_sat_u");
    if (subtract)
        operation = by_sign(s, "sub_sat_s", "sub_sat_u");
    return apply(out, operation, s, count, x, &y);
}

bool WasmLaneOperations::population(const LaneOperand &out, Scalar s,
                                    uint64_t count, const LaneOperand &x)
{
    return scalar_size(s) == 1 && apply(out, "popcnt", s, count, x, nullptr);
}

bool WasmLaneOperations::copy(const LaneOperand &out, const LaneOperand &x,
                              uint64_t size)
{
    if (part_of(size) != 16)
        return false;
    for (uint64_t at = 0; at < size; at += 16)
        store_part(out, at, load_part(x, at, 16), 16);
    return true;
}

/* ---- conversions ---- */

Value WasmLaneOperations::byte_shuffle(Value x, Value y,
                                       const std::array<uint8_t, 16> &from)
{
    return b.shuffle_bytes(any_lanes, x, y, from);
}

Value WasmLaneOperations::widened(Value x, uint32_t from, bool is_signed,
                                  bool high)
{
    static constexpr std::array<std::array<const char *, 4>, 3> names = {{
        {"extend_low_i8x16_u", "extend_low_i8x16_s", "extend_high_i8x16_u",
         "extend_high_i8x16_s"},
        {"extend_low_i16x8_u", "extend_low_i16x8_s", "extend_high_i16x8_u",
         "extend_high_i16x8_s"},
        {"extend_low_i32x4_u", "extend_low_i32x4_s", "extend_high_i32x4_u",
         "extend_high_i32x4_s"},
    }};
    static constexpr std::array<const char *, 3> shapes = {"i16x8", "i32x4",
                                                           "i64x2"};
    const auto width = static_cast<size_t>(std::countr_zero(from));

    return instruction(shapes[width],
                       names[width][size_t{2} * static_cast<size_t>(high) +
                                    static_cast<size_t>(is_signed)],
                       x, x);
}

/* the low half of each lane of `from` bytes of x, then of y */
Value WasmLaneOperations::cut(Value x, Value y, uint32_t from)
{
    const uint32_t to = from / 2;
    std::array<uint8_t, 16> bytes{};

    for (uint32_t k = 0; k < 16; k++)
        bytes[k] = static_cast<uint8_t>(k / to * from + k % to);
    return byte_shuffle(x, y, bytes);
}

bool WasmLaneOperations::convert(const LaneOperand &out, Scalar to,
                                 uint64_t count, const LaneOperand &x,
                                 Scalar from)
{
    const bool to_float = scalar_is_float(to),
               from_float = scalar_is_float(from);
    const uint32_t to_size = scalar_size(to), from_size = scalar_size(from);
    const uint32_t out_bytes = part_of(count * to_size),
                   in_bytes = part_of(count * from_size);

    /* (no instruction converts a 64-bit integer) */
    if (!out_bytes || !in_bytes || x.every || to == Scalar::Bool ||
        from == Scalar::Bool || (to_float && !from_float && from_size == 8) ||
        (!to_float && from_float && to_size == 8))
        return false;
    /* the lanes, at most 16 bytes of the narrower ones, in registers; all is
       read first: out may be x's object */
    struct Row {
        std::array<Value, 8> items = {};
        uint32_t count = 0;
    };
    const uint64_t lanes =
        std::min<uint64_t>(count, 16 / std::min(to_size, from_size));
    constexpr uint32_t rows_max = 16;
    std::array<Row, rows_max> rows{};
    if (count / lanes > rows_max)
        return false;
    for (uint64_t first = 0; first < count; first += lanes) {
        Row &row = rows[first / lanes];

        for (uint64_t at = 0; at < lanes * from_size; at += in_bytes)
            row.items[row.count++] =
                load_part(x, first * from_size + at, in_bytes);
    }
    auto registers = [lanes](uint32_t size) {
        return static_cast<uint32_t>((lanes * size + 15) / 16);
    };
    auto widen = [&](Row &row, uint32_t size, auto &&one) {
        Row made;
        made.count = registers(2 * size);
        for (uint32_t k = 0; k < made.count; k++)
            made.items[k] = one(row.items[k / 2], k % 2 != 0);
        row = made;
    };
    auto narrow = [&](Row &row, uint32_t size) {
        Row made;
        made.count = registers(size / 2);
        for (uint32_t k = 0; k < made.count; k++)
            made.items[k] =
                cut(row.items[2 * k],
                    row.items[std::min(2 * k + 1, row.count - 1)], size);
        row = made;
    };
    /* (the high half of a register, for an instruction that reads the low) */
    auto lowered = [&](Value v, bool high) {
        if (!high)
            return v;
        return byte_shuffle(
            v, v, {8, 9, 10, 11, 12, 13, 14, 15, 8, 9, 10, 11, 12, 13, 14, 15});
    };
    for (uint64_t first = 0; first < count; first += lanes) {
        Row &row = rows[first / lanes];
        uint32_t size = from_size;
        bool is_signed = scalar_is_signed(from);
        auto extended = [&](Value v, bool high) {
            return widened(v, size, is_signed, high);
        };
        /* two registers of f64x2, each made one with its low half */
        auto halved = [&](const char *shape, const char *operation) {
            Row made;
            made.count = registers(4);
            for (uint32_t k = 0; k < row.count; k++)
                row.items[k] =
                    instruction(shape, operation, row.items[k], row.items[k]);
            for (uint32_t k = 0; k < made.count; k++) {
                made.items[k] = row.items[2 * k];
                if (2 * k + 1 < row.count)
                    made.items[k] =
                        cut(row.items[2 * k], row.items[2 * k + 1], 16);
            }
            row = made;
            size = 4;
        };
        if (from_float && to_float) {
            if (from_size > to_size)
                halved("f32x4", "demote_f64x2_zero");
            else if (from_size < to_size)
                widen(row, 4, [&](Value v, bool high) {
                    v = lowered(v, high);
                    return instruction("f64x2", "promote_low_f32x4", v, v);
                });
        } else if (from_float) {
            /* (narrower lanes by way of an int) */
            const bool as_signed = scalar_is_signed(to) || to_size < 4;
            if (from_size == 8) {
                if (as_signed)
                    halved("i32x4", "trunc_sat_f64x2_s_zero");
                else
                    halved("i32x4", "trunc_sat_f64x2_u_zero");
            } else {
                const char *operation = "trunc_sat_f32x4_u";
                if (as_signed)
                    operation = "trunc_sat_f32x4_s";
                for (uint32_t k = 0; k < row.count; k++)
                    row.items[k] = instruction("i32x4", operation, row.items[k],
                                               row.items[k]);
            }
            for (; size > to_size; size /= 2)
                narrow(row, size);
        } else {
            uint32_t want = to_size;
            if (to_float)
                want = 4;
            for (; size > want; size /= 2)
                narrow(row, size);
            for (; size < want; size *= 2)
                widen(row, size, extended);
            const bool widened_lanes = from_size < 4;
            is_signed = is_signed || widened_lanes;
            if (to_float && to_size == 4) {
                const char *operation = "convert_i32x4_u";
                if (is_signed)
                    operation = "convert_i32x4_s";
                for (uint32_t k = 0; k < row.count; k++)
                    row.items[k] = instruction("f32x4", operation, row.items[k],
                                               row.items[k]);
            } else if (to_float) {
                const char *operation = "convert_low_i32x4_u";
                if (is_signed)
                    operation = "convert_low_i32x4_s";
                widen(row, 4, [&](Value v, bool high) {
                    v = lowered(v, high);
                    return instruction("f64x2", operation, v, v);
                });
            }
        }
    }
    for (uint64_t first = 0; first < count; first += lanes) {
        const Row &row = rows[first / lanes];

        for (uint32_t k = 0; k < row.count; k++)
            store_part(out, first * to_size + uint64_t{16} * k, row.items[k],
                       out_bytes);
    }
    return true;
}

/* ---- shuffles ---- */

bool WasmLaneOperations::shuffle(const LaneOperand &out, uint32_t lane_bytes,
                                 uint32_t count, const int32_t *from,
                                 const LaneOperand &x, const LaneOperand &y,
                                 uint64_t operand_bytes)
{
    const uint32_t size = lane_bytes * count;
    const uint32_t bytes = part_of(size), in_bytes = part_of(operand_bytes);
    constexpr uint32_t PARTS_MAX = SHUFFLE_LANES_MAX / 2;
    std::array<Value, PARTS_MAX> parts{}, loaded{};

    if (!bytes || !in_bytes || size > 16 * PARTS_MAX ||
        2 * operand_bytes > uint64_t{16} * PARTS_MAX || x.every || y.every)
        return false;
    /* register `at` of the two operands' in a row */
    auto source = [&](uint64_t at) {
        Value &held = loaded[at];
        if (!held) {
            const uint64_t offset = at * in_bytes;
            if (offset < operand_bytes)
                held = load_part(x, offset, in_bytes);
            else
                held = load_part(y, offset - operand_bytes, in_bytes);
        }
        return held;
    };
    for (uint32_t part = 0; part < size / bytes; part++) {
        std::array<int32_t, 16> wanted{};
        for (uint32_t k = 0; k < 16; k++) {
            /* (past a short vector's end: its own bytes again) */
            const uint32_t at = part * bytes + k % bytes;
            const int32_t lane = from[at / lane_bytes];

            wanted[k] = -1;
            if (lane >= 0)
                wanted[k] = static_cast<int32_t>(
                    static_cast<uint32_t>(lane) * lane_bytes + at % lane_bytes);
        }
        /* the registers read, two at once, then each other joined in */
        Value held;
        std::array<bool, 16> done{};
        for (;;) {
            std::array<int64_t, 2> pair = {-1, -1};
            uint32_t given = 0, limit = 2;
            if (held)
                limit = 1;
            for (uint32_t k = 0; k < 16 && given < limit; k++) {
                if (wanted[k] < 0 || done[k])
                    continue;
                const int64_t at = wanted[k] / static_cast<int32_t>(in_bytes);
                if (given && pair[0] == at)
                    continue;
                pair[given++] = at;
            }
            if (!given)
                break;
            std::array<uint8_t, 16> choices{};
            bool in_place = !held && given == 1;
            for (uint32_t k = 0; k < 16; k++) {
                choices[k] = static_cast<uint8_t>(k);
                if (wanted[k] < 0 || done[k])
                    continue;
                const auto at = static_cast<uint32_t>(wanted[k]) / in_bytes,
                           inside = static_cast<uint32_t>(wanted[k]) % in_bytes;
                if (at != pair[0] && at != pair[1])
                    continue;
                choices[k] = static_cast<uint8_t>(inside);
                if (held || at != pair[0])
                    choices[k] += 16;
                done[k] = true;
                in_place = in_place && inside == k % in_bytes;
            }
            const Value first = source(static_cast<uint64_t>(pair[0]));
            if (in_place) {
                held = first;
            } else if (held) {
                held = byte_shuffle(held, first, choices);
            } else {
                Value second = first;
                if (given == 2)
                    second = source(static_cast<uint64_t>(pair[1]));
                held = byte_shuffle(first, second, choices);
            }
        }
        if (!held)
            held = source(0);
        parts[part] = held;
    }
    for (uint32_t part = 0; part < size / bytes; part++)
        store_part(out, uint64_t{part} * bytes, parts[part], bytes);
    return true;
}

/* ---- clang's __builtin_wasm_ functions ---- */

static vir::Type result_type(char letter, uint32_t pointer_bytes)
{
    switch (letter) {
    case 'i':
    case ' ': /* (none: a value nobody reads) */
        return vir::Type::I32;
    case 'l':
        return vir::Type::I64;
    case 'f':
        return vir::Type::F32;
    case 'd':
        return vir::Type::F64;
    case 'e':
        return vir::Type::Externref;
    case 'n':
        if (pointer_bytes == 4)
            return vir::Type::I32;
        return vir::Type::I64;
    default:
        return any_lanes;
    }
}

std::optional<Value> WasmLaneOperations::call(const frontend::WasmBuiltin &row,
                                              BuiltinCall &e)
{
    std::array<Value, 3> values = {};
    std::array<uint8_t, 16> bytes = {};
    uint32_t operands = 0;
    uint32_t choices = 0;
    for (uint32_t i = 0; i < e.count(); i++) {
        if (frontend::wasm_builtin_takes_constant(row, i)) {
            auto choice = e.constant(i);
            if (!choice || (row.form == frontend::WasmBuiltinForm::Throw &&
                            static_cast<uint64_t>(*choice) >=
                                frontend::wasm_throw_instructions.size()))
                return std::nullopt;
            bytes[choices++] = static_cast<uint8_t>(*choice & 31);
            continue;
        }
        Value v = e.value(i);
        if (e.shape(i).is_vector())
            v = b.load_vector(v, any_lanes, e.shape(i).align);
        values[operands++] = v;
    }
    const Value made = builtin(row, values.data(), operands, bytes);
    if (!e.result().is_vector())
        return made;
    Value to = e.destination();
    b.store_vector(to, made, 16);
    return to;
}

Value WasmLaneOperations::builtin(const frontend::WasmBuiltin &row,
                                  const Value *arguments, uint32_t count,
                                  const std::array<uint8_t, 16> &bytes)
{
    using Form = frontend::WasmBuiltinForm;

    if (row.form == Form::Shuffle)
        return b.shuffle_bytes(any_lanes, arguments[0], arguments[1], bytes);
    if (row.form == Form::Select)
        return b.bit_select(any_lanes, arguments[2], arguments[0],
                            arguments[1]);
    if (row.form == Form::Memory) {
        arguments++;
        count--;
    }
    std::string_view instruction = row.instruction;
    if (row.form == Form::Throw)
        instruction = frontend::wasm_throw_instructions[bytes[0]];
    std::array<Value, 3> x{};
    for (uint32_t k = 0; k < count; k++)
        x[k] = arguments[k];
    if (row.form == Form::Operator) {
        const uint32_t at =
            ::wasm::operator_named(::wasm::vector_operators, row.instruction);
        if (!count)
            x[0] = b.integer(vir::Type::I32, 0);
        if (count < 2)
            x[1] = x[0];
        return b.wasm(
            result_type(::wasm::vector_operators[at].result, b.pointer_size()),
            x[0], x[1], ::wasm::vector_operator_code(at));
    }
    /* (the operands the instruction has not are values all the same) */
    for (uint32_t k = count; k < x.size(); k++)
        x[k] = b.integer(vir::Type::I32, 0);
    const uint32_t at =
        ::wasm::operator_named(::wasm::effect_operators, instruction);
    return b.wasm_effect(
        result_type(::wasm::effect_operators[at].result, b.pointer_size()),
        x[0], x[1], x[2], at);
}

Value WasmLaneOperations::null_reference()
{
    return builtin(*frontend::wasm_builtin_named("__builtin_wasm_ref_null_"
                                                 "extern"),
                   nullptr, 0, {});
}

/* (each row names an instruction, and has its count of operands) */
static_assert(std::ranges::all_of(
    frontend::wasm_builtins, [](const frontend::WasmBuiltin &row) {
        using Form = frontend::WasmBuiltinForm;
        if (row.form == Form::Operator)
            return ::wasm::operator_named(::wasm::vector_operators,
                                          row.instruction) !=
                   ::wasm::vector_operator_none;
        return row.form == Form::Shuffle || row.form == Form::Select ||
               row.form == Form::Half || row.form == Form::Throw ||
               ::wasm::operator_named(::wasm::effect_operators,
                                      row.instruction) !=
                   ::wasm::vector_operator_none;
    }));
static_assert(std::ranges::is_sorted(frontend::wasm_builtins, {},
                                     [](const frontend::WasmBuiltin &row) {
                                         return std::string_view(row.name);
                                     }));

} // namespace codegen::gen
