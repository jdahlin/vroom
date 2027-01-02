/* lane-operations.cpp: vector operators as arm64's Advanced SIMD
   instructions (include/codegen/lane-operations.h) */
#include <array>
#include <bit>
#include <string_view>

#include "codegen/lane-operations.h"
#include "common/fail.h"

namespace codegen::gen
{

namespace
{
constexpr vir::Type any_lanes = vir::Type::I64x2;
constexpr uint32_t NOT = 0x6e205800u | vir::NeonUnary;       /* mvn */
constexpr uint32_t DUP_BYTES = 0x4e010c00u | vir::NeonUnary; /* dup .16b, w */

/* the lanes an instruction's name begins with */
struct Shape {
    bool is_float = false;
    uint32_t scale = 0; /* log2 of a lane's bytes */

    explicit Shape(std::string_view name)
    {
        static constexpr std::array<std::string_view, 4> integers = {
            "i8x16", "i16x8", "i32x4", "i64x2"};

        is_float = name.front() == 'f';
        if (is_float)
            scale = 2 + static_cast<uint32_t>(name == "f64x2");
        for (uint32_t k = 0; k < integers.size(); k++)
            if (integers[k] == name)
                scale = k;
    }
    /* VIR's type of such lanes; bytes have none */
    vir::Type type() const
    {
        if (is_float && scale == 3)
            return vir::Type::F64x2;
        if (is_float)
            return vir::Type::F32x4;
        static constexpr std::array<vir::Type, 4> integers = {
            vir::Type::Void, vir::Type::I16x8, vir::Type::I32x4,
            vir::Type::I64x2};
        return integers[scale];
    }
};

/* the instructions alike for every size of lane, which is in bits 22 and 23;
   those of floats have bit 22 alone, set for doubles */
struct Row {
    std::string_view name;
    uint32_t word;
    bool is_swapped = false; /* y comes first */
};
constexpr auto integer_rows = std::to_array<Row>({
    {.name = "add", .word = 0x4e208400u},
    {.name = "sub", .word = 0x6e208400u},
    {.name = "mul", .word = 0x4e209c00u},
    {.name = "neg", .word = 0x6e20b800u | vir::NeonUnary},
    {.name = "abs", .word = 0x4e20b800u | vir::NeonUnary},
    {.name = "popcnt", .word = 0x4e205800u | vir::NeonUnary},
    {.name = "eq", .word = 0x6e208c00u},
    {.name = "gt_s", .word = 0x4e203400u},
    {.name = "ge_s", .word = 0x4e203c00u},
    {.name = "gt_u", .word = 0x6e203400u},
    {.name = "ge_u", .word = 0x6e203c00u},
    {.name = "lt_s", .word = 0x4e203400u, .is_swapped = true},
    {.name = "le_s", .word = 0x4e203c00u, .is_swapped = true},
    {.name = "lt_u", .word = 0x6e203400u, .is_swapped = true},
    {.name = "le_u", .word = 0x6e203c00u, .is_swapped = true},
    {.name = "min_s", .word = 0x4e206c00u},
    {.name = "max_s", .word = 0x4e206400u},
    {.name = "min_u", .word = 0x6e206c00u},
    {.name = "max_u", .word = 0x6e206400u},
    {.name = "add_sat_s", .word = 0x4e200c00u},
    {.name = "add_sat_u", .word = 0x6e200c00u},
    {.name = "sub_sat_s", .word = 0x4e202c00u},
    {.name = "sub_sat_u", .word = 0x6e202c00u},
});
constexpr auto float_rows = std::to_array<Row>({
    {.name = "abs", .word = 0x4ea0f800u | vir::NeonUnary},
    {.name = "min", .word = 0x4ea0c400u}, /* fminnm */
    {.name = "max", .word = 0x4e20c400u},
});

/* conversions: one instruction or two, each of one register */
struct Conversion {
    std::string_view name;
    uint32_t first, second = 0;
};
constexpr auto conversions = std::to_array<Conversion>({
    {.name = "demote_f64x2_zero", .first = 0x0e616800u}, /* fcvtn */
    {.name = "promote_low_f32x4", .first = 0x0e617800u}, /* fcvtl */
    /* fcvtzs and sqxtn, fcvtzu and uqxtn */
    {.name = "trunc_sat_f64x2_s_zero",
     .first = 0x4ee1b800u,
     .second = 0x0ea14800u},
    {.name = "trunc_sat_f64x2_u_zero",
     .first = 0x6ee1b800u,
     .second = 0x2ea14800u},
    {.name = "trunc_sat_f32x4_s", .first = 0x4ea1b800u},
    {.name = "trunc_sat_f32x4_u", .first = 0x6ea1b800u},
    {.name = "convert_i32x4_s", .first = 0x4e21d800u}, /* scvtf, ucvtf */
    {.name = "convert_i32x4_u", .first = 0x6e21d800u},
    /* sshll and scvtf, ushll and ucvtf */
    {.name = "convert_low_i32x4_s",
     .first = 0x0f20a400u,
     .second = 0x4e61d800u},
    {.name = "convert_low_i32x4_u",
     .first = 0x2f20a400u,
     .second = 0x6e61d800u},
    /* sshll, ushll, sshll2, ushll2 */
    {.name = "extend_low_i8x16_s", .first = 0x0f08a400u},
    {.name = "extend_low_i8x16_u", .first = 0x2f08a400u},
    {.name = "extend_high_i8x16_s", .first = 0x4f08a400u},
    {.name = "extend_high_i8x16_u", .first = 0x6f08a400u},
    {.name = "extend_low_i16x8_s", .first = 0x0f10a400u},
    {.name = "extend_low_i16x8_u", .first = 0x2f10a400u},
    {.name = "extend_high_i16x8_s", .first = 0x4f10a400u},
    {.name = "extend_high_i16x8_u", .first = 0x6f10a400u},
    {.name = "extend_low_i32x4_s", .first = 0x0f20a400u},
    {.name = "extend_low_i32x4_u", .first = 0x2f20a400u},
    {.name = "extend_high_i32x4_s", .first = 0x4f20a400u},
    {.name = "extend_high_i32x4_u", .first = 0x6f20a400u},
});

struct Arithmetic {
    std::string_view name;
    Binary operation;
};
constexpr auto arithmetic = std::to_array<Arithmetic>({
    {.name = "add", .operation = Binary::Add},
    {.name = "sub", .operation = Binary::Sub},
    {.name = "mul", .operation = Binary::Mul},
    {.name = "div", .operation = Binary::Div},
});

/* an order of the lanes, by the first two letters of its name */
bool compare_named(std::string_view name, Compare *c)
{
    static constexpr std::array<std::string_view, 6> names = {"eq", "ne", "lt",
                                                              "le", "gt", "ge"};

    if (name.size() != 2 && !name.ends_with("_s") && !name.ends_with("_u"))
        return false;
    for (uint32_t k = 0; k < names.size(); k++)
        if (name.substr(0, 2) == names[k] && (name.size() == 2 || k >= 2)) {
            *c = static_cast<Compare>(k);
            return true;
        }
    return false;
}
} // namespace

/* x shifted by a scalar, or by the counts in a vector's lanes.  ushl
   and sshl go right by a negative count: the lowering makes an immediate of
   one that is known (arch/a64/vir/vector-moves.cpp) */
Value Arm64LaneOperations::shifted(uint32_t scale, Value x, Value count,
                                   bool left, bool is_signed)
{
    static constexpr std::array<Scalar, 4> lanes = {Scalar::I8, Scalar::I16,
                                                    Scalar::I32, Scalar::I64};
    uint32_t word = 0x6e204400u; /* ushl */
    if (is_signed)
        word = 0x4e204400u;
    if (!vir::type_is_vector(count.type)) {
        if (!left)
            count = b.negate(count);
        if (scale == 3 && count.type == vir::Type::I32)
            count = b.convert(count, Scalar::I32, Scalar::I64);
        count = every_lane(count, lanes[scale]);
    } else if (!left) {
        count = b.neon(any_lanes, count, count,
                       0x6e20b800u | scale << 22 | vir::NeonUnary);
    }
    return b.neon(any_lanes, x, count, word | scale << 22);
}

/* there is no product of 64-bit lanes: two in general registers */
Value Arm64LaneOperations::multiply_words(Value x, Value y)
{
    std::array<Value, 2> made{};

    for (uint32_t k = 0; k < 2; k++)
        made[k] = b.binary(Binary::Mul, b.extract_lane(vir::Type::I64, x, k),
                           b.extract_lane(vir::Type::I64, y, k), false, false);
    return b.insert_lane(any_lanes, b.splat_lanes(any_lanes, made[0]), made[1],
                         1);
}

Value Arm64LaneOperations::instruction(const char *shape_name,
                                       const char *operation, Value x, Value y,
                                       vir::Type type, uint32_t bytes)
{
    const std::string_view name = operation;

    if (std::string_view(shape_name) == "v128") {
        if (name == "not")
            return b.neon(type, x, x, NOT);
        Binary o = Binary::And;
        if (name == "or")
            o = Binary::Or;
        else if (name == "xor")
            o = Binary::Xor;
        return b.binary(o, x, y, false, false);
    }
    const Shape shape(shape_name);
    if (name == "splat")
        return b.neon(type, x, x, DUP_BYTES);
    if (name == "shl" || name.starts_with("shr"))
        return shifted(shape.scale, x, y, name == "shl", name == "shr_s");
    for (const Conversion &row : conversions) {
        if (row.name != name)
            continue;
        const Value made = b.neon(type, x, x, row.first | vir::NeonUnary);
        if (!row.second)
            return made;
        return b.neon(type, made, made, row.second | vir::NeonUnary);
    }
    const vir::Type lanes = shape.type();
    if (name == "mul" && lanes == vir::Type::I64x2)
        return multiply_words(x, y);
    /* (the lanes above a short vector's are zeros: 0 / 0 would raise
       "invalid") */
    if (name == "div" && bytes < 16 && shape.scale == 3)
        return b.neon(type, x, y, 0x1e601800u); /* fdiv d */
    if (name == "div" && bytes < 16)
        return b.neon(type, x, y, 0x2e20fc00u); /* fdiv .2s */
    if (lanes != vir::Type::Void) {
        for (const Arithmetic &row : arithmetic)
            if (row.name == name)
                return b.bitcast(b.binary(row.operation, b.bitcast(x, lanes),
                                          b.bitcast(y, lanes), false, false),
                                 type);
        if (name == "neg" && shape.is_float)
            return b.bitcast(b.negate(b.bitcast(x, lanes)), type);
        Compare c{};
        if (name == "ne" && bytes < 16 && shape.is_float) {
            const Value same = instruction(shape_name, "eq", x, y, type, bytes);
            return b.neon(type, same, same, NOT);
        }
        if (compare_named(name, &c))
            return b.bitcast(b.compare_lanes(c, b.bitcast(x, lanes),
                                             b.bitcast(y, lanes),
                                             !name.ends_with("_u")),
                             type);
    }
    if (shape.is_float) {
        for (const Row &row : float_rows)
            if (row.name == name)
                return b.neon(type, x, y, row.word | (shape.scale - 2) << 22);
    } else {
        if (name == "ne") {
            const Value same =
                b.neon(type, x, y, 0x6e208c00u | shape.scale << 22);
            return b.neon(type, same, same, NOT);
        }
        for (const Row &row : integer_rows) {
            if (row.name != name)
                continue;
            if (row.is_swapped)
                return b.neon(type, y, x, row.word | shape.scale << 22);
            return b.neon(type, x, y, row.word | shape.scale << 22);
        }
    }
    VBUG("no such instruction in arch/a64/codegen/lane-operations.cpp");
}

/* 8 bytes are a d register, with zeros above them, and 4 bytes an s register */
Value Arm64LaneOperations::load_part(const LaneOperand &x, uint64_t at,
                                     uint32_t bytes)
{
    if (bytes == 16)
        return RegisterLaneOperations::load_part(x, at, bytes);
    Value address = x.address;
    if (at)
        address = b.offset(address, static_cast<int64_t>(at));
    Place place = {.address = address,
                   .scalar = Scalar::F64,
                   .align = align_at(x.align, at)};
    if (bytes == 8)
        return b.bitcast(
            b.insert_lane(vir::Type::F64x2,
                          b.splat_lanes(vir::Type::F64x2, b.load(place)),
                          b.floating(vir::Type::F64, 0), 1),
            any_lanes);
    place.scalar = Scalar::F32;
    return b.bitcast(b.splat_lanes(vir::Type::F32x4, b.load(place)), any_lanes);
}

void Arm64LaneOperations::store_part(const LaneOperand &out, uint64_t at,
                                     Value v, uint32_t bytes)
{
    if (bytes == 16) {
        RegisterLaneOperations::store_part(out, at, v, bytes);
        return;
    }
    Value address = out.address;
    if (at)
        address = b.offset(address, static_cast<int64_t>(at));
    const uint32_t align = align_at(out.align, at);
    if (bytes == 8)
        b.store(
            {.address = address, .scalar = Scalar::F64, .align = align},
            b.extract_lane(vir::Type::F64, b.bitcast(v, vir::Type::F64x2), 0));
    else
        b.store(
            {.address = address, .scalar = Scalar::F32, .align = align},
            b.extract_lane(vir::Type::F32, b.bitcast(v, vir::Type::F32x4), 0));
}

} // namespace codegen::gen
