/*
 * builtin-code.cpp: include/codegen/x86-builtins.h.
 */
#include <algorithm>
#include <array>
#include <bit>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <utility>

#include "codegen/x86-builtins.h"
#include "common/fail.h"

import vir;

namespace codegen::gen
{

X86BuiltinMeaning x86_builtin_meaning(const X86BuiltinCall &call,
                                      X86Features features)
{
    return {.name = x64_builtin_name(call),
            .code = x64_stencil_code(call, features),
            .in_block = x64_arguments_in_block(call),
            .op = x64_operator_of(call, features)};
}

std::optional<Value> X86BuiltinCode::call(BuiltinCall &e,
                                          const X86BuiltinMeaning &meaning)
{
    using Problem = X86StencilCode::Problem;
    if (meaning.op.kind != X86Operator::Kind::None)
        return machine_operator(e, meaning.op);
    if (auto made = mask_operator(meaning.name,
                                  meaning.code.problem == Problem::Feature, e))
        return made;
    if (meaning.code.problem != Problem::None)
        return std::nullopt;
    return stencil(e, meaning);
}

/* ---- operands ---- */

/* the general register's scalar that has the bits of a mask */
static Scalar mask_scalar(const BuiltinCall::Shape &mask)
{
    if (mask.size == 8)
        return Scalar::U64;
    return Scalar::U32;
}

Value X86BuiltinCode::mask(BuiltinCall &e, uint32_t i)
{
    const BuiltinCall::Shape of = e.shape(i);
    return b.convert(e.value(i), of.scalar, mask_scalar(of));
}

Vector X86BuiltinCode::vector(BuiltinCall &e, uint32_t i)
{
    const BuiltinCall::Shape of = e.shape(i);
    return {.at = e.value(i), .align = of.align, .size = of.size};
}

std::optional<Value> X86BuiltinCode::in_register(BuiltinCall &e, uint32_t i)
{
    const vir::Type type = vectors.integer_register(e.shape(i).size);
    if (!e.shape(i).is_vector() || type == vir::Type::Void)
        return std::nullopt;
    const Vector held = vector(e, i);
    return b.load_vector(held.at, type, held.align);
}

/* ---- masks and general registers ---- */

/* the operations on masks (the k instructions) and on the bits of general
   registers: an integer's; none: `name` is no such builtin */
std::optional<Value> X86BuiltinCode::mask_operator(const char *name,
                                                   bool lacks_feature,
                                                   BuiltinCall &e)
{
    struct MaskOperator {
        const char *name;
        MaskOperation operation;
    };
    static constexpr auto operators = std::to_array<MaskOperator>({
        {.name = "kmov", .operation = MaskOperation::Copy},
        {.name = "knot", .operation = MaskOperation::Not},
        {.name = "kandn", .operation = MaskOperation::AndNot},
        {.name = "kand", .operation = MaskOperation::And},
        {.name = "kortestz", .operation = MaskOperation::NoneOfEither},
        {.name = "kortestc", .operation = MaskOperation::AllOfEither},
        {.name = "kor", .operation = MaskOperation::Or},
        {.name = "kxnor", .operation = MaskOperation::ExclusiveNor},
        {.name = "kxor", .operation = MaskOperation::ExclusiveOr},
        {.name = "kadd", .operation = MaskOperation::Add},
        {.name = "ktestz", .operation = MaskOperation::NoneOfBoth},
        {.name = "ktestc", .operation = MaskOperation::NoneBeyond},
        {.name = "kshiftli", .operation = MaskOperation::ShiftLeft},
        {.name = "kshiftri", .operation = MaskOperation::ShiftRight},
        {.name = "lzcnt_u", .operation = MaskOperation::LeadingZeros},
        {.name = "tzcnt_u", .operation = MaskOperation::TrailingZeros},
        {.name = "bzhi_", .operation = MaskOperation::ZeroHigh},
        {.name = "pext_", .operation = MaskOperation::Gather},
        {.name = "pdep_", .operation = MaskOperation::Scatter},
    });
    constexpr std::string_view prefix = "__builtin_ia32_";
    if (strncmp(name, prefix.data(), prefix.size()) != 0)
        return std::nullopt;
    name += prefix.size();
    std::optional<MaskOperation> operation;
    for (const MaskOperator &known : operators)
        if (!operation && !strncmp(name, known.name, strlen(known.name)))
            operation = known.operation;
    if (!operation)
        return std::nullopt;
    /* (the counts have code without their instruction) */
    if (lacks_feature && *operation != MaskOperation::LeadingZeros &&
        *operation != MaskOperation::TrailingZeros)
        return std::nullopt;
    std::array<Value, 2> x;
    if (!e.count() || e.count() > x.size() || !e.result().is_scalar())
        return std::nullopt;
    for (uint32_t i = 0; i < e.count(); i++)
        if (!e.shape(i).is_scalar())
            return std::nullopt;
    const uint32_t width = scalar_size(e.shape(0).scalar) * 8;
    /* (the zeros of a word are its own: the instruction of 16 bits) */
    if ((*operation == MaskOperation::LeadingZeros ||
         *operation == MaskOperation::TrailingZeros) &&
        width < 32)
        return std::nullopt;
    /* (the bits above a mask's lanes are clear) */
    Scalar bits = Scalar::U32;
    if (width == 64)
        bits = Scalar::U64;
    for (uint32_t i = 0; i < e.count(); i++)
        x[i] = b.convert(e.value(i), e.shape(i).scalar, bits);
    const vir::Type type = scalar_type(bits);
    const auto op = [&](Binary o, Value l, Value r) {
        return b.binary(o, l, r, false, false);
    };
    Value all = b.integer(type, static_cast<int64_t>(~0ULL >> (64 - width)));
    Value zero = b.integer(type, 0);
    const Scalar to = e.result().scalar;
    const auto result = [&](Value value) { return b.convert(value, bits, to); };
    const auto general = [&](const char *mnemonic) {
        uint32_t code = 0;
        if (!x64_operator_named(mnemonic, -1, &code))
            VBUG("no such instruction");
        return b.x86(type, x[0], x[1], code);
    };
    switch (*operation) {
    case MaskOperation::Copy:
        return result(x[0]);
    case MaskOperation::Not:
        return result(op(Binary::Xor, x[0], all));
    case MaskOperation::AndNot:
        return result(op(Binary::And, op(Binary::Xor, x[0], all), x[1]));
    case MaskOperation::And:
        return result(op(Binary::And, x[0], x[1]));
    case MaskOperation::Or:
        return result(op(Binary::Or, x[0], x[1]));
    case MaskOperation::ExclusiveOr:
        return result(op(Binary::Xor, x[0], x[1]));
    case MaskOperation::ExclusiveNor:
        return result(op(Binary::Xor, op(Binary::Xor, x[0], x[1]), all));
    case MaskOperation::Add:
        return result(op(Binary::And, op(Binary::Add, x[0], x[1]), all));
    case MaskOperation::NoneOfEither:
        return b.compare(Compare::Eq, op(Binary::Or, x[0], x[1]), zero, false);
    case MaskOperation::AllOfEither:
        return b.compare(Compare::Eq, op(Binary::Or, x[0], x[1]), all, false);
    case MaskOperation::NoneOfBoth:
        return b.compare(Compare::Eq, op(Binary::And, x[0], x[1]), zero, false);
    case MaskOperation::NoneBeyond:
        return b.compare(Compare::Eq,
                         op(Binary::And, op(Binary::Xor, x[0], all), x[1]),
                         zero, false);
    case MaskOperation::ShiftLeft:
    case MaskOperation::ShiftRight: {
        /* (an instruction's constant byte: at a mask's width and above, no
           bit is left) */
        auto by_constant = e.constant(1);
        if (!by_constant)
            return std::nullopt;
        auto count = static_cast<uint64_t>(*by_constant);
        count &= 255;
        if (count >= width)
            return result(zero);
        Value by = b.integer(type, static_cast<int64_t>(count));
        if (*operation == MaskOperation::ShiftRight)
            return result(op(Binary::Shr, x[0], by));
        return result(op(Binary::And, op(Binary::Shl, x[0], by), all));
    }
    case MaskOperation::LeadingZeros:
        return result(b.bits(vir::Op::Clz, x[0]));
    case MaskOperation::TrailingZeros:
        return result(b.bits(vir::Op::Ctz, x[0]));
    case MaskOperation::ZeroHigh:
        return result(general("bzhi"));
    case MaskOperation::Gather:
        return result(general("pext"));
    case MaskOperation::Scatter:
        return result(general("pdep"));
    }
    return std::nullopt;
}

Value X86BuiltinCode::checksum(BuiltinCall &e)
{
    const auto width_log2 =
        static_cast<uint32_t>(std::countr_zero(scalar_size(e.shape(1).scalar)));
    std::array<Value, 2> wide;
    for (uint32_t i = 0; i < wide.size(); i++)
        wide[i] = b.convert(e.value(i), e.shape(i).scalar, Scalar::U64);
    return b.convert(b.crc32c(wide[0], wide[1], width_log2), Scalar::U64,
                     e.result().scalar);
}

/* ---- stencils ---- */

/* the back end's code for a builtin, which reads the operands and writes the result in one block: the result first,
   each in whole 16 bytes */
std::optional<Value> X86BuiltinCode::stencil(BuiltinCall &e,
                                             const X86BuiltinMeaning &of)
{
    using Kind = BuiltinCall::Shape::Kind;
    const BuiltinCall::Shape result = e.result();
    uint64_t size = result.block_bytes();
    for (uint32_t i = 0; i < e.count(); i++)
        if (of.in_block >> i & 1)
            size += e.shape(i).block_bytes();
    Value block = b.slot(std::max<uint64_t>(size, 16), 16);
    uint64_t at = result.block_bytes();
    for (uint32_t i = 0; i < e.count(); i++) {
        if (!(of.in_block >> i & 1))
            continue;
        Value to = b.offset(block, static_cast<int64_t>(at));
        const BuiltinCall::Shape given = e.shape(i);
        switch (given.kind) {
        case Kind::Vector:
            vectors.copy(to, 16, e.value(i), given.align, given.size);
            break;
        case Kind::Half:
            b.copy(to, 16, e.value(i), 2, 2);
            break;
        case Kind::Scalar:
            b.store({.address = to, .scalar = given.scalar, .align = 16},
                    e.value(i));
            break;
        case Kind::Void:
            return std::nullopt;
        }
        at += given.block_bytes();
    }
    b.stencil(of.code.code, block, of.code.constants);
    switch (result.kind) {
    case Kind::Void:
        break;
    case Kind::Scalar:
        return b.load({.address = block, .scalar = result.scalar, .align = 16});
    case Kind::Half: {
        Value to = e.destination();
        b.copy(to, 2, block, 16, 2);
        return to;
    }
    case Kind::Vector: {
        Value to = e.destination();
        vectors.copy(to, result.align, block, 16, result.size);
        return to;
    }
    }
    return b.integer(vir::Type::I32, 0);
}

/* ---- operators ---- */

/* of three operands (X86Operator::Kind::Dot) */
std::optional<Value> X86BuiltinCode::dot_operator(BuiltinCall &e,
                                                  const X86Operator &op)
{
    const BuiltinCall::Shape result = e.result();
    const vir::Type type = vectors.whole_register(result.size);
    std::array<Value, 3> given;
    if (type == vir::Type::Void || e.count() < given.size())
        return std::nullopt;
    for (uint32_t i = 0; i < given.size(); i++) {
        if ((!i && op.mask_first) || (i == 2 && op.mask_last)) {
            given[i] = mask(e, i);
            continue;
        }
        if (!e.shape(i).is_vector())
            return std::nullopt;
        const Vector held = vector(e, i);
        given[i] = b.load_vector(held.at, type, held.align);
    }
    Value to = e.destination();
    b.store_vector(to,
                   b.x86_dot(type, op.code, given[op.order[0]],
                             given[op.order[1]], given[op.order[2]]),
                   result.align);
    return to;
}

/* a load or store of the lanes that a mask names (X86Operator::Kind::MaskLoad and MaskStore) */
std::optional<Value> X86BuiltinCode::mask_memory(BuiltinCall &e,
                                                 const X86Operator &op)
{
    Value address = e.value(0);
    if (!e.shape(1).is_vector())
        return std::nullopt;
    const Vector held = vector(e, 1);
    const vir::Type type = vectors.whole_register(held.size);
    if (type == vir::Type::Void)
        return std::nullopt;
    Value lanes = b.load_vector(held.at, type, held.align);
    Value named = mask(e, 2);
    if (op.kind == X86Operator::Kind::MaskStore) {
        b.x86_mask_store(op.code, address, lanes, named);
        return b.integer(vir::Type::I32, 0);
    }
    Value to = e.destination();
    b.store_vector(to, b.x86_mask_load(op.code, address, lanes, named),
                   e.result().align);
    return to;
}

/* vectors of several widths, a compare to a mask, a gather, or a vector of any value */
std::optional<Value> X86BuiltinCode::mixed_operator(BuiltinCall &e,
                                                    const X86Operator &op)
{
    using Kind = X86Operator::Kind;
    /* (a gather's: the source, the address, the indices, the mask; then the scale) */
    std::array<Value, 4> gather;
    for (uint32_t i = 0; op.kind == Kind::Gather && i < gather.size(); i++) {
        if (i == 1) {
            gather[i] = e.value(i);
        } else if (i == 2 || op.masked) {
            auto held = in_register(e, i);
            if (!held)
                return std::nullopt;
            gather[i] = *held;
        }
    }
    std::array<Value, 2> given;
    for (uint32_t i = 0; i < op.operands; i++) {
        auto held = in_register(e, i);
        if (!held)
            return std::nullopt;
        given[op.order[i]] = *held;
    }
    if (op.operands == 1)
        given[1] = given[0];
    const BuiltinCall::Shape result = e.result();
    if (result.is_scalar()) {
        Value made = b.x86(scalar_type(mask_scalar(result)), given[0], given[1],
                           op.code);
        if (!op.among)
            return made;
        Value among = b.convert(e.value(op.among), e.shape(op.among).scalar,
                                mask_scalar(result));
        return b.binary(Binary::And, made, among, false, false);
    }
    const vir::Type type = vectors.integer_register(result.size);
    Value to = e.destination();
    /* (_mm256_undefined_ps needs AVX alone, where no register holds 32 bytes) */
    if (op.kind == Kind::Zero && type == vir::Type::Void) {
        b.fill(to, result.align, 0, result.size);
        return to;
    }
    Value made;
    if (op.kind == Kind::Zero)
        made = b.splat_lanes(type, b.integer(vir::Type::I64, 0));
    else if (op.kind == Kind::Gather)
        made = b.x86_gather(type, op.code, gather[2], gather[1], gather[0],
                            gather[3]);
    else
        made = b.x86(type, given[0], given[1], op.code);
    b.store_vector(to, made, result.align);
    return to;
}

/* one x86 operator, on the whole vectors or on each 16 bytes of them */
std::optional<Value> X86BuiltinCode::machine_operator(BuiltinCall &e,
                                                      const X86Operator &op)
{
    using Kind = X86Operator::Kind;
    for (uint32_t i = 0; i < e.count(); i++)
        if (op.drops(i) && !(op.kind == Kind::Count && i == 1))
            e.discard(i);
    const BuiltinCall::Shape result = e.result();
    switch (op.kind) {
    case Kind::Dot:
        return dot_operator(e, op);
    case Kind::MaskLoad:
    case Kind::MaskStore:
        return mask_memory(e, op);
    case Kind::Load: {
        Value from = e.value(0);
        Value to = e.destination();
        vectors.copy(to, result.align, from, 1, result.size);
        return to;
    }
    case Kind::Mixed:
    case Kind::Gather:
    case Kind::Zero:
        return mixed_operator(e, op);
    default:
        break;
    }
    std::array<Vector, 2> x;
    uint32_t count = op.operands;
    if (op.kind == Kind::Count)
        count = 1;
    for (uint32_t i = 0; i < count; i++) {
        if (!e.shape(i).is_vector())
            return std::nullopt;
        x[i] = vector(e, i);
    }
    Value amount;
    if (op.kind == Kind::Count)
        amount = b.low_lane(e.value(1));
    if (count == 1)
        x[1] = x[0];
    else if (op.order[0])
        std::swap(x[0], x[1]);
    if (op.kind == Kind::Scalar) {
        const vir::Type from = vectors.integer_register(x[0].size);
        if (from == vir::Type::Void)
            return std::nullopt;
        Value held = b.load_vector(x[0].at, from, x[0].align);
        return b.x86(vir::Type::I32, held, held, op.code);
    }
    Value to = e.destination();
    vir::Type type = vectors.integer_register(result.size);
    /* (vrcp14ps of a zmm register needs AVX-512F alone, and is no instruction on 16 bytes) */
    if (op.kind == Kind::Whole)
        type = vectors.whole_register(result.size);
    uint64_t step = result.size;
    if (type == vir::Type::Void) {
        type = vir::Type::I64x2;
        step = 16;
    }
    const auto aligned = [](uint32_t align, uint64_t at) {
        return at ? std::min(align, 16U) : align;
    };
    for (uint64_t at = 0; at < result.size; at += step) {
        const auto offset = static_cast<int64_t>(at);
        Value l = b.load_vector(b.offset(x[0].at, offset), type,
                                aligned(x[0].align, at));
        Value r = l;
        if (op.kind == Kind::Count)
            r = amount;
        else if (count > 1 && x[1].at.id != x[0].at.id)
            r = b.load_vector(b.offset(x[1].at, offset), type,
                              aligned(x[1].align, at));
        b.store_vector(b.offset(to, offset), b.x86(type, l, r, op.code),
                       aligned(result.align, at));
    }
    return to;
}

std::optional<Value> X86BuiltinCode::blend_bytes(BuiltinCall &e)
{
    uint32_t greater = 0;
    if (vectors.integer_register(16) == vir::Type::Void ||
        !x64_operator_named("pcmpgtb", -1, &greater))
        return std::nullopt;
    Value to = e.destination();
    std::array<Value, 3> v;
    for (uint32_t i = 0; i < v.size(); i++)
        v[i] = *in_register(e, i);
    Value zero = b.splat(vectors.word(0));
    Value chosen = b.x86(vir::Type::I64x2, zero, v[2], greater);
    b.store_vector(to, b.bit_select(vir::Type::I64x2, chosen, v[1], v[0]), 16);
    return to;
}

} // namespace codegen::gen
