/* lane-operations.cpp: vector operators as whole-register instructions
   (include/codegen/lane-operations.h) */
#include <algorithm>
#include <array>
#include <bit>

#include "codegen/lane-operations.h"
#include "codegen/x86-stencil.h"
#include "common/fail.h"
#include "vir/word-division.h"

namespace codegen::gen
{

namespace
{

vir::Type register_type(uint32_t bytes)
{
    if (bytes == 64)
        return vir::Type::I64x8;
    if (bytes == 32)
        return vir::Type::I64x4;
    return vir::Type::I64x2;
}

uint32_t align_at(uint32_t align, uint64_t offset)
{
    if (!offset)
        return align;
    return std::min(align, uint32_t{1} << std::countr_zero(offset));
}

/* names by lane width: 1, 2, 4, 8 bytes; "" where there is none */
using ByWidth = std::array<const char *, 4>;

const char *of_width(const ByWidth &names, Scalar s)
{
    return names[static_cast<size_t>(std::countr_zero(scalar_size(s)))];
}

const char *of_float(const char *single, const char *twice, Scalar s)
{
    if (s == Scalar::F32)
        return single;
    return twice;
}

const char *arithmetic_mnemonic(Binary o, Scalar s, uint32_t bytes)
{
    static constexpr ByWidth adds = {"paddb", "paddw", "paddd", "paddq"};
    static constexpr ByWidth subtracts = {"psubb", "psubw", "psubd", "psubq"};
    if (scalar_is_float(s)) {
        switch (o) {
        case Binary::Add:
            return of_float("addps", "addpd", s);
        case Binary::Sub:
            return of_float("subps", "subpd", s);
        case Binary::Mul:
            return of_float("mulps", "mulpd", s);
        case Binary::Div:
            return of_float("divps", "divpd", s);
        default:
            return "";
        }
    }
    switch (o) {
    case Binary::Add:
        return of_width(adds, s);
    case Binary::Sub:
        return of_width(subtracts, s);
    case Binary::Mul:
        if (scalar_size(s) == 2)
            return "pmullw";
        /* (SSE2 alone has no pmulld) */
        if (scalar_size(s) == 4 && bytes > 16)
            return "pmulld";
        return "";
    case Binary::And:
        return "pand";
    case Binary::Or:
        return "por";
    case Binary::Xor:
        return "pxor";
    default:
        return "";
    }
}

/* the sign bit of each lane as wide as s, in 64 bits */
uint64_t sign_pattern(Scalar s)
{
    static constexpr std::array<uint64_t, 4> signs = {
        0x8080808080808080, 0x8000800080008000, 0x8000000080000000,
        0x8000000000000000};
    return signs[static_cast<size_t>(std::countr_zero(scalar_size(s)))];
}

/* the comparison as cmpps's and vpcmp's immediate (the ordered predicates;
   ne is unordered) */
struct Predicate {
    uint32_t immediate;
    bool swapped;
};

Predicate predicate(Compare c)
{
    switch (c) {
    case Compare::Eq:
        return {.immediate = 0, .swapped = false};
    case Compare::Ne:
        return {.immediate = 4, .swapped = false};
    case Compare::Lt:
        return {.immediate = 1, .swapped = false};
    case Compare::Le:
        return {.immediate = 2, .swapped = false};
    case Compare::Gt:
        return {.immediate = 1, .swapped = true};
    case Compare::Ge:
        return {.immediate = 2, .swapped = true};
    }
    return {.immediate = 0, .swapped = false};
}

} // namespace

/* ---- operands ---- */

/* the part a vector of size bytes goes in: the widest register it fills a
   whole number of times; 0: none */
uint32_t X64LaneOperations::part_bytes(uint64_t size, uint32_t widest) const
{
    if (!b.targets_x86_64() || !widest)
        return 0;
    if (size == 8) /* (the low half of an xmm register) */
        return 8;
    if (size < 16 || size % 16)
        return 0;
    uint32_t bytes = widest;
    while (bytes >= 16 && size % bytes)
        bytes /= 2;
    if (bytes < 16)
        return 0;
    return bytes;
}

Value X64LaneOperations::load_part(const LaneOperand &x, uint64_t at,
                                   uint32_t bytes)
{
    Value address = x.address;
    if (at)
        address = b.offset(address, static_cast<int64_t>(at));
    /* (the high half is unspecified: an 8-byte part's is never read) */
    uint32_t low = 0;
    if (bytes < 16 && x64_operator_named("movq", -1, &low)) {
        Scalar whole = Scalar::F64;
        if (bytes == 4)
            whole = Scalar::F32;
        Value v = b.load({.address = address,
                          .scalar = whole,
                          .align = align_at(x.align, at)});
        return b.x86(vir::Type::I64x2, v, v, low);
    }
    return b.load_vector(address, register_type(bytes), align_at(x.align, at));
}

void X64LaneOperations::store_part(const LaneOperand &out, uint64_t at, Value v,
                                   uint32_t bytes)
{
    Value address = out.address;
    if (at)
        address = b.offset(address, static_cast<int64_t>(at));
    if (bytes == 4) {
        b.store(
            {.address = address,
             .scalar = Scalar::F32,
             .align = align_at(out.align, at)},
            b.extract_lane(vir::Type::F32, b.bitcast(v, vir::Type::F32x4), 0));
        return;
    }
    if (bytes == 8) {
        b.store(
            {.address = address,
             .scalar = Scalar::F64,
             .align = align_at(out.align, at)},
            b.extract_lane(vir::Type::F64, b.bitcast(v, vir::Type::F64x2), 0));
        return;
    }
    b.store_vector(address, v, align_at(out.align, at));
}

/* the code of a mnemonic written here: one the table lacks is a bug, not a
   vector left as it was */
static uint32_t operator_code(const char *mnemonic)
{
    uint32_t code = 0;
    if (!x64_operator_named(mnemonic, -1, &code))
        VBUG("x86 operator not in x64_x86_operators");
    return code;
}

Value X64LaneOperations::pattern_lanes(uint64_t pattern, uint32_t bytes)
{
    return b.splat_lanes(
        register_type(bytes),
        b.integer(vir::Type::I64, static_cast<int64_t>(pattern)));
}

/* the scalar v, an s, in every lane of a register */
Value X64LaneOperations::every_lane(Value v, Scalar s, uint32_t bytes)
{
    static constexpr ByWidth broadcasts = {"pbroadcastb", "pbroadcastw",
                                           "pbroadcastd", ""};
    uint32_t size = scalar_size(s);
    uint64_t known = 0;
    if (b.constant_bits(v, known)) {
        uint32_t width = 8 * size;
        known &= ~uint64_t{0} >> (64 - width);
        for (; width < 64; width *= 2)
            known |= known << width;
        return pattern_lanes(known, bytes);
    }
    uint32_t code = 0;
    if (scalar_is_float(s)) {
        /* (from the vector register it is in) */
        if (bytes > 16 &&
            x64_operator_named(of_float("broadcastss", "broadcastsd", s), -1,
                               &code))
            return b.x86(register_type(bytes), v, v, code);
        vir::Type lanes = vir::Type::F32x4;
        if (s == Scalar::F64)
            lanes = vir::Type::F64x2;
        return b.bitcast(b.splat_lanes(lanes, v), vir::Type::I64x2);
    }
    if (size == 8)
        return b.splat_lanes(register_type(bytes), v);
    if (bytes > 16 && x64_operator_named(of_width(broadcasts, s), -1, &code))
        return b.x86(register_type(bytes), v, v, code);
    vir::Type type = vir::Type::I32x4;
    if (size == 2) {
        type = vir::Type::I16x8;
    } else if (size == 1) {
        Value low =
            b.binary(Binary::And, v, b.integer(v.type, 0xff), false, false);
        v = b.binary(Binary::Mul, low, b.integer(v.type, 0x01010101), false,
                     false);
    }
    return b.bitcast(b.splat_lanes(type, v), vir::Type::I64x2);
}

/* ---- operators ---- */

bool X64LaneOperations::apply(const LaneOperand &out, Scalar s, uint64_t count,
                              const LaneOperand &x, const LaneOperand &y,
                              uint32_t bytes, const Plan &plan)
{
    const uint64_t size = count * scalar_size(s);
    const vir::Type type = register_type(bytes);
    std::array<Value, 2> v;
    std::array<const LaneOperand *, 2> from = {&x, &y};
    uint32_t exclusive = 0;
    Value flipped, ones;
    if (!x64_operator_named("pxor", -1, &exclusive))
        return false;
    if (plan.biased)
        flipped = pattern_lanes(sign_pattern(s), bytes);
    if (plan.inverted)
        ones = pattern_lanes(~uint64_t{0}, bytes);
    for (size_t k = 0; k < 2; k++) {
        if (from[k]->register_value)
            v[k] = from[k]->register_value;
        if (!from[k]->every)
            continue;
        v[k] = every_lane(from[k]->every, s, bytes);
        if (plan.biased)
            v[k] = b.x86(type, v[k], flipped, exclusive);
    }
    for (uint64_t at = 0; at < size; at += bytes) {
        for (size_t k = 0; k < 2; k++) {
            if (from[k]->every || from[k]->register_value)
                continue;
            if (k && !x.every && x.address.id == y.address.id) {
                v[1] = v[0];
                continue;
            }
            v[k] = load_part(*from[k], at, bytes);
            if (plan.biased)
                v[k] = b.x86(type, v[k], flipped, exclusive);
        }
        Value made;
        if (plan.swapped)
            made = b.x86(type, v[1], v[0], plan.code);
        else
            made = b.x86(type, v[0], v[1], plan.code);
        if (plan.equals_first)
            made = b.x86(type, made, v[0], plan.equal_code);
        if (plan.inverted)
            made = b.x86(type, made, ones, exclusive);
        store_part(out, at, made, bytes);
    }
    return true;
}

bool X64LaneOperations::plan_shift(Binary o, Scalar s, uint32_t bytes,
                                   Plan &plan) const
{
    static constexpr ByWidth left = {"", "psllvw", "psllvd", "psllvq"};
    static constexpr ByWidth right = {"", "psrlvw", "psrlvd", "psrlvq"};
    static constexpr ByWidth signed_right = {"", "psravw", "psravd", "psravq"};
    const char *mnemonic = of_width(left, s);
    bool arithmetic = o == Binary::Shr && scalar_is_signed(s);
    if (arithmetic)
        mnemonic = of_width(signed_right, s);
    else if (o == Binary::Shr)
        mnemonic = of_width(right, s);
    /* (AVX2 has the dwords and qwords but vpsravq, AVX-512BW all) */
    uint32_t size = scalar_size(s);
    if (bytes < 32 || (bytes == 32 && (size == 2 || (size == 8 && arithmetic))))
        return false;
    return *mnemonic && x64_operator_named(mnemonic, -1, &plan.code);
}

bool X64LaneOperations::binary(const LaneOperand &out, Binary o, Scalar s,
                               uint64_t count, const LaneOperand &x,
                               const LaneOperand &y)
{
    const uint64_t size = count * scalar_size(s);
    Plan plan;
    if (o == Binary::Shl || o == Binary::Shr) {
        if (scalar_is_float(s))
            return false;
        uint32_t bytes = part_bytes(size, integer_bytes);
        uint64_t known = 0;
        if (bytes && y.every) {
            static constexpr ByWidth left = {"", "psllw", "pslld", "psllq"};
            static constexpr ByWidth right = {"", "psrlw", "psrld", "psrlq"};
            static constexpr ByWidth signed_right = {"", "psraw", "psrad", ""};
            const char *mnemonic = of_width(left, s);
            if (o == Binary::Shr && scalar_is_signed(s))
                mnemonic = of_width(signed_right, s);
            else if (o == Binary::Shr)
                mnemonic = of_width(right, s);
            if (*mnemonic && !b.constant_bits(y.every, known) &&
                x64_operator_named(mnemonic, -1, &plan.code)) {
                /* by one count, in the low half of a register: x86-operators has the
                   instruction by a constant once inlining makes it one */
                const Value zeros = pattern_lanes(0, 16);
                const Value low = b.convert(y.every, s, Scalar::U64);
                const LaneOperand by = {.register_value = b.insert_lane(
                                            vir::Type::I64x2, zeros, low, 0)};
                return apply(out, s, count, x, by, bytes, plan);
            }
            /* by one constant: in the instruction */
            if (*mnemonic && !x.every && b.constant_bits(y.every, known) &&
                known < uint64_t{8} * scalar_size(s) &&
                x64_operator_named(mnemonic, static_cast<int>(known),
                                   &plan.code))
                return apply(out, s, count, x, x, bytes, plan);
        }
        return bytes && plan_shift(o, s, bytes, plan) &&
               apply(out, s, count, x, y, bytes, plan);
    }
    uint64_t divisor = 0;
    if ((o == Binary::Div || o == Binary::Rem) && y.every && !x.every &&
        b.constant_bits(y.every, divisor))
        return divide(out, o, s, count, x, divisor);
    if (o == Binary::Div && s == Scalar::U16 && divides_later)
        return divide_words(out, size, x, y);
    /* (AVX alone has the 256-bit float operations, but no broadcast from a
       general register) */
    uint32_t widest = integer_bytes;
    if (scalar_is_float(s) && !x.every && !y.every)
        widest = float_bytes;
    uint32_t bytes = 0;
    if (integer_bytes)
        bytes = part_bytes(size, widest);
    const char *mnemonic = arithmetic_mnemonic(o, s, bytes);
    return bytes && *mnemonic && x64_operator_named(mnemonic, -1, &plan.code) &&
           apply(out, s, count, x, y, bytes, plan);
}

/* unsigned lanes by one constant: a power of two by a shift or a mask, words
   by the high half of a product (vir/word-division.h) */
bool X64LaneOperations::divide(const LaneOperand &out, Binary o, Scalar s,
                               uint64_t count, const LaneOperand &x,
                               uint64_t divisor)
{
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_bytes(size, integer_bytes);
    const uint32_t width = 8 * scalar_size(s);
    if (scalar_is_float(s) || scalar_is_signed(s) || !bytes)
        return false;
    divisor &= ~uint64_t{0} >> (64 - width);
    if (!divisor)
        return false;
    if (std::has_single_bit(divisor)) {
        const uint64_t mask = divisor - 1;
        if (o == Binary::Rem)
            return binary(out, Binary::And, s, count, x,
                          {.every = b.integer(scalar_type(s),
                                              static_cast<int64_t>(mask))});
        return binary(
            out, Binary::Shr, s, count, x,
            {.every = b.integer(scalar_type(s), std::countr_zero(divisor))});
    }
    if (width != 16 || o != Binary::Div)
        return false;
    const vir::WordDivision by =
        vir::word_division(static_cast<uint32_t>(divisor));
    uint32_t high = 0, subtract = 0, halve = 0, sum = 0, shift = 0;
    if (!x64_operator_named("pmulhuw", -1, &high) ||
        !x64_operator_named("psubw", -1, &subtract) ||
        !x64_operator_named("psrlw", 1, &halve) ||
        !x64_operator_named("paddw", -1, &sum) ||
        !x64_operator_named("psrlw", static_cast<int>(by.shift), &shift))
        return false;
    const vir::Type type = register_type(bytes);
    Value factor =
        pattern_lanes(by.multiplier * uint64_t{0x0001000100010001}, bytes);
    for (uint64_t at = 0; at < size; at += bytes) {
        Value v = load_part(x, at, bytes);
        Value t = b.x86(type, v, factor, high);
        if (by.wide) {
            Value rest = b.x86(type, v, t, subtract);
            rest = b.x86(type, rest, rest, halve);
            t = b.x86(type, rest, t, sum);
        }
        if (by.shift)
            t = b.x86(type, t, t, shift);
        store_part(out, at, t, bytes);
    }
    return true;
}

/* unsigned words by words that inlining may show to be constants */
bool X64LaneOperations::divide_words(const LaneOperand &out, uint64_t size,
                                     const LaneOperand &x, const LaneOperand &y)
{
    /* (not 8 bytes: the register's high half would be divided too) */
    if (part_bytes(size, integer_bytes) < 16)
        return false;
    const std::array<const LaneOperand *, 2> from = {&x, &y};
    std::array<Value, 2> v;
    for (size_t k = 0; k < 2; k++)
        if (from[k]->every)
            v[k] = b.bitcast(every_lane(from[k]->every, Scalar::U16, 16),
                             vir::Type::I16x8);
    for (uint64_t at = 0; at < size; at += 16) {
        for (size_t k = 0; k < 2; k++)
            if (!from[k]->every)
                v[k] = b.bitcast(load_part(*from[k], at, 16), vir::Type::I16x8);
        const Value made = b.binary(Binary::Div, v[0], v[1], false, false);
        store_part(out, at, b.bitcast(made, vir::Type::I64x2), 16);
    }
    return true;
}

bool X64LaneOperations::plan_compare(Compare c, Scalar s, uint32_t bytes,
                                     Plan &plan) const
{
    const Predicate p = predicate(c);
    if (scalar_is_float(s)) {
        plan.swapped = p.swapped;
        return x64_operator_with_immediate(of_float("cmpps", "cmppd", s),
                                           p.immediate, &plan.code);
    }
    const uint32_t size = scalar_size(s);
    const bool ordered = c != Compare::Eq && c != Compare::Ne;
    if (bytes == 64) {
        /* vpcmp and vpcmpu have every predicate */
        static constexpr ByWidth with_sign = {"pcmpb", "pcmpw", "pcmpd",
                                              "pcmpq"};
        static constexpr ByWidth without = {"pcmpub", "pcmpuw", "pcmpud",
                                            "pcmpuq"};
        const char *mnemonic = of_width(without, s);
        if (scalar_is_signed(s) || !ordered)
            mnemonic = of_width(with_sign, s);
        plan.swapped = p.swapped;
        return x64_operator_with_immediate(mnemonic, p.immediate, &plan.code);
    }
    static constexpr ByWidth equal = {"pcmpeqb", "pcmpeqw", "pcmpeqd",
                                      "pcmpeqq"};
    static constexpr ByWidth greater = {"pcmpgtb", "pcmpgtw", "pcmpgtd",
                                        "pcmpgtq"};
    /* (SSE2 has no qword compares) */
    if (size == 8 && bytes < 32)
        return false;
    if (!ordered) {
        plan.inverted = c == Compare::Ne;
        return x64_operator_named(of_width(equal, s), -1, &plan.code);
    }
    if (!scalar_is_signed(s) && size < 8 && (size == 1 || bytes == 32)) {
        /* x <= y where the lesser is x, x >= y where the greater is */
        static constexpr ByWidth least = {"pminub", "pminuw", "pminud", ""};
        static constexpr ByWidth most = {"pmaxub", "pmaxuw", "pmaxud", ""};
        const char *mnemonic = of_width(least, s);
        if (c == Compare::Ge || c == Compare::Lt)
            mnemonic = of_width(most, s);
        plan.equals_first = true;
        plan.inverted = c == Compare::Lt || c == Compare::Gt;
        return x64_operator_named(mnemonic, -1, &plan.code) &&
               x64_operator_named(of_width(equal, s), -1, &plan.equal_code);
    }
    /* only "greater" exists, of signed lanes: x < y is y > x, x <= y is not
       x > y */
    plan.biased = !scalar_is_signed(s);
    plan.swapped = c == Compare::Lt || c == Compare::Ge;
    plan.inverted = c == Compare::Le || c == Compare::Ge;
    return x64_operator_named(of_width(greater, s), -1, &plan.code);
}

bool X64LaneOperations::compare(const LaneOperand &out, Compare c, Scalar s,
                                uint64_t count, const LaneOperand &x,
                                const LaneOperand &y)
{
    uint32_t bytes = part_bytes(count * scalar_size(s), integer_bytes);
    Plan plan;
    return bytes && plan_compare(c, s, bytes, plan) &&
           apply(out, s, count, x, y, bytes, plan);
}

/* out = x op the pattern in every 64 bits */
bool X64LaneOperations::bitwise(const LaneOperand &out, Scalar s,
                                uint64_t count, const LaneOperand &x,
                                const char *mnemonic, uint64_t pattern)
{
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_bytes(size, integer_bytes);
    uint32_t code = 0;
    if (!bytes || !x64_operator_named(mnemonic, -1, &code))
        return false;
    Value bits = pattern_lanes(pattern, bytes);
    for (uint64_t at = 0; at < size; at += bytes)
        store_part(
            out, at,
            b.x86(register_type(bytes), load_part(x, at, bytes), bits, code),
            bytes);
    return true;
}

bool X64LaneOperations::negate(const LaneOperand &out, Scalar s, uint64_t count,
                               const LaneOperand &x)
{
    if (scalar_is_float(s))
        return bitwise(out, s, count, x, "pxor", sign_pattern(s));
    LaneOperand zero = {.every = b.integer(scalar_type(s), 0)};
    return binary(out, Binary::Sub, s, count, zero, x);
}

bool X64LaneOperations::complement(const LaneOperand &out, Scalar s,
                                   uint64_t count, const LaneOperand &x)
{
    return bitwise(out, s, count, x, "pxor", ~uint64_t{0});
}

bool X64LaneOperations::splat(const LaneOperand &out, Scalar s, uint64_t count,
                              Value v)
{
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_bytes(size, integer_bytes);
    if (!bytes)
        return false;
    Value all = every_lane(v, s, bytes);
    for (uint64_t at = 0; at < size; at += bytes)
        store_part(out, at, all, bytes);
    return true;
}

bool X64LaneOperations::chosen(const LaneOperand &out, bool larger, Scalar s,
                               uint64_t count, const LaneOperand &x,
                               const LaneOperand &y)
{
    static constexpr std::array<std::array<ByWidth, 2>, 2> names = {
        {{{{"pminub", "pminuw", "pminud", ""},
           {"pminsb", "pminsw", "pminsd", ""}}},
         {{{"pmaxub", "pmaxuw", "pmaxud", ""},
           {"pmaxsb", "pmaxsw", "pmaxsd", ""}}}}};
    const uint32_t bytes = part_bytes(count * scalar_size(s), integer_bytes);
    /* (minps and maxps are not the builtins' minnum and maxnum) */
    if (!bytes || scalar_is_float(s))
        return false;
    const uint32_t size = scalar_size(s);
    const bool is_signed = scalar_is_signed(s);
    /* (SSE2: unsigned bytes and signed words; no qwords here) */
    if ((bytes <= 16 && !(size == 1 && !is_signed) &&
         !(size == 2 && is_signed)) ||
        size == 8)
        return false;
    Plan plan;
    const char *mnemonic = of_width(
        names[static_cast<size_t>(larger)][static_cast<size_t>(is_signed)], s);
    return x64_operator_named(mnemonic, -1, &plan.code) &&
           apply(out, s, count, x, y, bytes, plan);
}

bool X64LaneOperations::least(const LaneOperand &out, Scalar s, uint64_t count,
                              const LaneOperand &x, const LaneOperand &y)
{
    return chosen(out, false, s, count, x, y);
}

bool X64LaneOperations::greatest(const LaneOperand &out, Scalar s,
                                 uint64_t count, const LaneOperand &x,
                                 const LaneOperand &y)
{
    return chosen(out, true, s, count, x, y);
}

bool X64LaneOperations::magnitude(const LaneOperand &out, Scalar s,
                                  uint64_t count, const LaneOperand &x)
{
    if (scalar_is_float(s))
        return bitwise(out, s, count, x, "pand", ~sign_pattern(s));
    static constexpr ByWidth names = {"pabsb", "pabsw", "pabsd", ""};
    const uint64_t size = count * scalar_size(s);
    const uint32_t bytes = part_bytes(size, integer_bytes);
    uint32_t code = 0;
    if (bytes < 32 || !scalar_is_signed(s) || !*of_width(names, s) ||
        !x64_unary_operator_named(of_width(names, s), &code))
        return false;
    for (uint64_t at = 0; at < size; at += bytes) {
        Value v = load_part(x, at, bytes);
        store_part(out, at, b.x86(register_type(bytes), v, v, code), bytes);
    }
    return true;
}

/* ---- conversions ---- */

bool X64LaneOperations::add_step(Steps &steps, const char *mnemonic,
                                 uint32_t bytes) const
{
    if (steps.count == steps.items.size() || bytes > integer_bytes)
        return false;
    Step &step = steps.items[steps.count++];
    step.kind = Step::Kind::Convert;
    /* (a result of 8 bytes is the low half of a register) */
    step.type = register_type(bytes);
    steps.bytes = bytes;
    return x64_unary_operator_named(mnemonic, &step.code);
}

/* the lanes of `bytes` bytes made half as wide by a saturating pack */
bool X64LaneOperations::pack_fours(Steps &steps, const char *mnemonic,
                                   uint32_t bytes) const
{
    if (steps.count == steps.items.size())
        return false;
    Step &packed = steps.items[steps.count++];
    packed.kind = Step::Kind::PackFours;
    packed.type = register_type(bytes);
    steps.bytes = 16;
    return x64_operator_named(mnemonic, -1, &packed.code);
}

/* lanes integers of from bytes made to bytes wide, extended or truncated */
bool X64LaneOperations::resize(Steps &steps, uint32_t lanes, uint32_t from,
                               uint32_t to, bool is_signed) const
{
    static constexpr ByWidth zero_extends = {"pmovzxbw", "pmovzxwd", "pmovzxdq",
                                             ""};
    static constexpr ByWidth sign_extends = {"pmovsxbw", "pmovsxwd", "pmovsxdq",
                                             ""};
    static constexpr ByWidth truncates = {"", "pmovwb", "pmovdw", "pmovqd"};
    static constexpr ByWidth packs = {"", "packuswb", "packusdw", ""};
    if (lanes == 16 && from == 1 && to == 4 && integer_bytes == 64) {
        if (is_signed)
            return add_step(steps, "pmovsxbd", 64);
        return add_step(steps, "pmovzxbd", 64);
    }
    for (; from < to; from *= 2) {
        auto width = static_cast<size_t>(std::countr_zero(from));
        const char *mnemonic = zero_extends[width];
        if (is_signed)
            mnemonic = sign_extends[width];
        if (lanes * from < 8 || !add_step(steps, mnemonic, lanes * from * 2))
            return false;
    }
    for (; from > to; from /= 2) {
        auto width = static_cast<size_t>(std::countr_zero(from));
        uint32_t bytes = lanes * from;
        if (bytes == 64 && from == 4 && to == 1)
            return add_step(steps, "pmovdb", 16);
        if (bytes == 64) {
            if (!add_step(steps, truncates[width], 32))
                return false;
            continue;
        }
        /* (narrower: pmov needs AVX-512VL; the lanes' high halves cleared,
           then the saturating pack) */
        if (bytes != 32 || !*packs[width] ||
            steps.count + 2 > steps.items.size())
            return false;
        Step &masked = steps.items[steps.count++];
        masked.kind = Step::Kind::Mask;
        masked.type = register_type(bytes);
        masked.bits = 0x00ff00ff00ff00ff;
        if (from == 4)
            masked.bits = 0x0000ffff0000ffff;
        if (!pack_fours(steps, packs[width], bytes))
            return false;
    }
    return true;
}

bool X64LaneOperations::plan_convert(Steps &steps, uint32_t lanes, Scalar from,
                                     Scalar to) const
{
    const uint32_t in = scalar_size(from), out = scalar_size(to);
    const bool float_from = scalar_is_float(from),
               float_to = scalar_is_float(to);
    if (!float_from && !float_to)
        return resize(steps, lanes, in, out, scalar_is_signed(from));
    if (float_from && float_to) {
        if (in == out)
            return true;
        if (in < out)
            return add_step(steps, "cvtps2pd", lanes * 8);
        return add_step(steps, "cvtpd2ps", lanes * 4);
    }
    if (float_to) {
        /* through dwords; unsigned ones have cvtudq2ps in AVX-512 alone */
        if (in == 8) {
            /* (AVX-512DQ's, which this layer has with whole registers) */
            static constexpr std::array<std::array<const char *, 2>, 2> names =
                {{{"cvtuqq2ps", "cvtqq2ps"}, {"cvtuqq2pd", "cvtqq2pd"}}};
            return lanes == 8 &&
                   add_step(steps,
                            names[static_cast<size_t>(out == 8)]
                                 [static_cast<size_t>(scalar_is_signed(from))],
                            lanes * out);
        }
        if (in < 4 && !resize(steps, lanes, in, 4, scalar_is_signed(from)))
            return false;
        if (from == Scalar::U32) {
            /* (AVX-512's at every width: a processor with its byte
               instructions, whole registers here, has the VL forms too) */
            if (integer_bytes < 64 || lanes * out < 32)
                return false;
            if (to == Scalar::F64)
                return add_step(steps, "cvtudq2pd", lanes * 8);
            return add_step(steps, "cvtudq2ps", lanes * 4);
        }
        if (to == Scalar::F64)
            return add_step(steps, "cvtdq2pd", lanes * 8);
        return add_step(steps, "cvtdq2ps", lanes * 4);
    }
    if (out == 8)
        return false;
    if (to == Scalar::U32) {
        if (integer_bytes < 64 || lanes * in < 32)
            return false;
        if (from == Scalar::F64)
            return add_step(steps, "cvttpd2udq", lanes * 4);
        return add_step(steps, "cvttps2udq", lanes * 4);
    }
    const char *mnemonic = "cvttps2dq";
    if (from == Scalar::F64)
        mnemonic = "cvttpd2dq";
    if (!add_step(steps, mnemonic, lanes * 4))
        return false;
    if (out == 2 && lanes == 8) {
        /* [ext:clang_convertvector] is a cast of each lane: one that does not fit is undefined
           ([conv.fpint]/1), so the pack need not cut anything off */
        if (scalar_is_signed(to))
            return pack_fours(steps, "packssdw", 32);
        return pack_fours(steps, "packusdw", 32);
    }
    return out == 4 || resize(steps, lanes, 4, out, false);
}

Value X64LaneOperations::run(const Steps &steps, Value v)
{
    for (uint32_t i = 0; i < steps.count; i++) {
        const Step &step = steps.items[i];
        switch (step.kind) {
        case Step::Kind::Convert:
            v = b.x86(step.type, v, v, step.code);
            break;
        case Step::Kind::Mask:
            v = b.x86(step.type, v,
                      pattern_lanes(step.bits, vir::type_size(step.type)),
                      operator_code("pand"));
            break;
        case Step::Kind::PackFours: {
            /* (the pack works on each 128-bit half: its qwords 0 and 2) */
            uint32_t gather = 0, low = 0;
            v = b.x86(step.type, v, v, step.code);
            if (x64_unary_operator_with_immediate("permq", 0x08, &gather) &&
                x64_unary_operator_with_immediate("extractf128", 0, &low)) {
                v = b.x86(step.type, v, v, gather);
                v = b.x86(vir::Type::I64x2, v, v, low);
            }
            break;
        }
        }
    }
    return v;
}

Value X64LaneOperations::both(const char *mnemonic, Value x, Value y)
{
    return b.x86(vir::Type::I64x2, x, y, operator_code(mnemonic));
}

Value X64LaneOperations::shifted(const char *mnemonic, Value v, uint32_t bits)
{
    uint32_t code = 0;
    if (!x64_operator_by_count(mnemonic, bits, &code))
        VBUG("x86 shift not in x64_x86_operators");
    return b.x86(vir::Type::I64x2, v, v, code);
}

/* the lanes of a row, integers of `from` bytes, each twice as wide: a lane joined with zeros, or
   with itself and shifted down */
void X64LaneOperations::widen(Row &row, uint32_t lanes, uint32_t from,
                              bool is_signed)
{
    static constexpr std::array<const char *, 2> low = {"punpcklbw",
                                                        "punpcklwd"};
    static constexpr std::array<const char *, 2> high = {"punpckhbw",
                                                         "punpckhwd"};
    static constexpr std::array<const char *, 2> shift = {"psraw", "psrad"};
    const uint32_t width = from - 1;
    Row wide;
    for (uint32_t i = 0; i < row.count; i++) {
        const Value v = row.items[i];
        Value other = v;
        if (!is_signed)
            other = pattern_lanes(0, 16);
        for (const auto &names : {low, high}) {
            if (wide.count * 16 >= lanes * from * 2)
                break;
            Value made = both(names[width], v, other);
            if (is_signed)
                made = shifted(shift[width], made, from * 8);
            wide.items[wide.count++] = made;
        }
    }
    row = wide;
}

/* the lanes of a row, integers of `from` bytes, cut off to `to` bytes and extended again: the
   packs saturate what is out of their range.  packssdw's is a signed word, also for a byte */
void X64LaneOperations::cut(Row &row, uint32_t from, uint32_t to,
                            bool is_signed)
{
    const uint32_t bits = 8 * (from - to);
    const char *up = "psllw", *down = "psraw";
    if (from == 4)
        up = "pslld", down = "psrad";
    uint64_t kept = 0x00ff00ff00ff00ff;
    if (from == 4)
        kept = 0x000000ff000000ff;
    for (uint32_t i = 0; i < row.count; i++) {
        if (to == 1 && !is_signed)
            row.items[i] = both("pand", row.items[i], pattern_lanes(kept, 16));
        else
            row.items[i] = shifted(down, shifted(up, row.items[i], bits), bits);
    }
}

/* the lanes of a row, integers of `from` bytes that fit, each half as wide */
void X64LaneOperations::pack(Row &row, uint32_t from, bool is_signed)
{
    const char *name = "packuswb";
    if (from == 4)
        name = "packssdw";
    else if (is_signed)
        name = "packsswb";
    Row packed;
    for (uint32_t i = 0; i < row.count; i += 2) {
        uint32_t second = i;
        if (i + 1 < row.count)
            second = i + 1;
        packed.items[packed.count++] =
            both(name, row.items[i], row.items[second]);
    }
    row = packed;
}

/* four dwords as floats.  Unsigned: the two halves of each as the fractions of 2^23 and 2^39, less
   both, so that the one sum rounds */
Value X64LaneOperations::to_float(Value v, bool is_signed)
{
    if (is_signed)
        return both("cvtdq2ps", v, v);
    Value low =
        both("por", both("pand", v, pattern_lanes(0x0000ffff0000ffff, 16)),
             pattern_lanes(0x4b0000004b000000, 16));
    Value high = both("por", shifted("psrld", v, 16),
                      pattern_lanes(0x5300000053000000, 16));
    high = both("subps", high, pattern_lanes(0x5300008053000080, 16));
    return both("addps", high, low);
}

/* four floats as dwords.  Unsigned: those from 2^31 convert to 0x80000000, whose sign chooses the
   conversion of the rest */
Value X64LaneOperations::from_float(Value v, bool is_signed)
{
    Value whole = both("cvttps2dq", v, v);
    if (is_signed)
        return whole;
    Value rest = both("subps", v, pattern_lanes(0x4f0000004f000000, 16));
    rest = both("cvttps2dq", rest, rest);
    return both("por", whole, both("pand", rest, shifted("psrad", whole, 31)));
}

/* with SSE2 alone: lanes of 1, 2 and 4 bytes, 4 to 16 of them at a time, the narrower side in one
   register */
bool X64LaneOperations::convert_by_halves(const LaneOperand &out, Scalar to,
                                          uint64_t count, const LaneOperand &x,
                                          Scalar from)
{
    const uint32_t in = scalar_size(from), size = scalar_size(to);
    const bool float_from = scalar_is_float(from),
               float_to = scalar_is_float(to);
    if (!b.targets_x86_64() || !float_bytes || !integer_bytes || in > 4 ||
        size > 4 || (float_from && in != 4) || (float_to && size != 4) ||
        (float_from && float_to))
        return false;
    const uint32_t wider = std::max(in, size), narrower = std::min(in, size);
    uint32_t lanes = 16 / narrower;
    while (lanes > 4 && count % lanes)
        lanes /= 2;
    if (count % lanes || lanes < 4 || lanes * wider < 8)
        return false;
    for (uint64_t lane = 0; lane < count; lane += lanes) {
        Row row;
        const uint32_t read = lanes * in, written = lanes * size;
        for (uint32_t at = 0; at < read; at += 16)
            row.items[row.count++] =
                load_part(x, lane * in + at, std::min(read, 16u));
        uint32_t width = in;
        for (; width < size; width *= 2)
            widen(row, lanes, width, scalar_is_signed(from));
        /* (a float of what was narrower is one of a small positive dword) */
        for (uint32_t i = 0; i < row.count; i++) {
            if (float_to)
                row.items[i] = to_float(row.items[i], from != Scalar::U32);
            else if (float_from)
                row.items[i] = from_float(row.items[i], to != Scalar::U32);
        }
        /* (a float has to fit, [conv.fpint]/1; packssdw takes a word for a signed one) */
        if (width > size && (!float_from || to == Scalar::U16))
            cut(row, width, size, scalar_is_signed(to));
        for (; width > size; width /= 2)
            pack(row, width, scalar_is_signed(to));
        for (uint32_t i = 0; i < row.count; i++)
            store_part(out, lane * size + i * uint64_t{16}, row.items[i],
                       std::min(written, 16u));
    }
    return true;
}

bool X64LaneOperations::convert(const LaneOperand &out, Scalar to,
                                uint64_t count, const LaneOperand &x,
                                Scalar from)
{
    if (from == Scalar::Bool || to == Scalar::Bool || from == Scalar::Ptr ||
        to == Scalar::Ptr)
        return false;
    return convert_whole(out, to, count, x, from) ||
           convert_by_halves(out, to, count, x, from);
}

/* with AVX2's extensions and AVX-512's truncations */
bool X64LaneOperations::convert_whole(const LaneOperand &out, Scalar to,
                                      uint64_t count, const LaneOperand &x,
                                      Scalar from)
{
    const uint32_t in = scalar_size(from), size = scalar_size(to);
    const uint32_t wider = std::max(in, size), narrower = std::min(in, size);
    /* the lanes of one part: the wider side fills a register (AVX2's
       extensions and up; SSE2 has few) */
    const uint32_t bytes = part_bytes(count * wider, integer_bytes);
    if (!bytes || integer_bytes < 32)
        return false;
    const uint32_t lanes = bytes / wider;
    if (lanes * narrower < 8)
        return false;
    Steps steps;
    steps.bytes = lanes * in;
    if (!plan_convert(steps, lanes, from, to))
        return false;
    const uint32_t made = lanes * size;
    if (made < 16 || made * 2 > integer_bytes || count % (lanes * 2)) {
        for (uint64_t lane = 0; lane < count; lane += lanes)
            store_part(out, lane * size,
                       run(steps, load_part(x, lane * in, lanes * in)), made);
        return true;
    }
    /* two halves are one register: a load of it is not forwarded from the
       stores of its halves */
    for (uint64_t lane = 0; lane < count; lane += lanes * 2) {
        Value low = run(steps, load_part(x, lane * in, lanes * in));
        Value high = run(steps, load_part(x, (lane + lanes) * in, lanes * in));
        store_part(out, lane * size, joined(low, high, made * 2), made * 2);
    }
    return true;
}

/* a register of bytes from its two halves */
Value X64LaneOperations::joined(Value low, Value high, uint32_t bytes)
{
    const char *mnemonic = "insertf128";
    if (bytes == 64)
        mnemonic = "inserti64x4";
    uint32_t code = 0;
    if (!x64_operator_with_immediate(mnemonic, 1, &code))
        return low;
    return b.x86(register_type(bytes), low, high, code);
}

/* in parts of the widest register, moves which the float ones do too */
bool X64LaneOperations::copy(const LaneOperand &out, const LaneOperand &x,
                             uint64_t size)
{
    uint32_t bytes = 0;
    if (integer_bytes)
        bytes = part_bytes(size, float_bytes);
    if (bytes < 16)
        return false;
    for (uint64_t at = 0; at < size; at += bytes)
        store_part(out, at, load_part(x, at, bytes), bytes);
    return true;
}

} // namespace codegen::gen
