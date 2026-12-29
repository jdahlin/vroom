/*
 * x86-builtins.cpp: x86-builtins.h (ported from vir-build/x86-builtins.cpp).
 */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::scalar_type;

X86Builtins::Value X86Builtins::refuse(Expression e, const char *what)
{
    lowering.refuse(e.where(), "expr.call", what);
    return b.integer(vir::Type::I32, 0);
}

/* the object the vector a call returns is made in: apart from its operands,
   which are objects of their own */
X86Builtins::Value X86Builtins::destination(Expression e, Optional<Value> into)
{
    if (into)
        return *into;
    return lowering.temporary(e.type(), b);
}

BackEnd::InstructionType X86Builtins::type_of(Type type) const
{
    type = lowering.context.unqualified(type);
    if (type.is_void())
        return {};
    auto vector = type.as_vector();
    if (!vector) {
        if (lowering.wide_kind(type) == WideKind::Half)
            return {.lane = Scalar::U16, .half = true};
        return {.lane = lowering.scalar_of(type)};
    }
    /* (a half's lanes are as wide as a short's) */
    return {.lane = lowering.scalar_of(vector->element()).value_or(Scalar::U16),
            .lanes = vector->lanes(),
            .half = lowering.wide_kind(vector->element()) == WideKind::Half};
}

X86Builtins::Value X86Builtins::call(Expression e, Optional<Value> into)
{
    const BuiltinDescriptor &builtin = *e.called().builtin_descriptor();
    switch (builtin.x86) {
    case X86Operation::None:
        break;
    case X86Operation::Crc32:
        return checksum(e);
    case X86Operation::AddCarry:
        return add_carry(e);
    /* (no code here uses the x87 registers MMX shares) */
    case X86Operation::Emms:
        return b.integer(vir::Type::I32, 0);
    case X86Operation::BlendBytes: {
        Value to = destination(e, into);
        if (!blend_bytes(e, to))
            return refuse(e, "lowering this builtin");
        return to;
    }
    case X86Operation::StringIndex:
    case X86Operation::StringMask:
        return string_compare("", e, into);
    case X86Operation::StringAbove:
        return string_compare("; seta %%al; movzbl %%al, %%eax", e, into);
    case X86Operation::StringCarry:
        return string_compare("; setb %%al; movzbl %%al, %%eax", e, into);
    case X86Operation::StringOverflow:
        return string_compare("; seto %%al; movzbl %%al, %%eax", e, into);
    case X86Operation::StringSign:
        return string_compare("; sets %%al; movzbl %%al, %%eax", e, into);
    case X86Operation::StringZero:
        return string_compare("; sete %%al; movzbl %%al, %%eax", e, into);
    default:
        if (auto made = instruction(builtin.x86, e))
            return *made;
        return lanes(builtin.x86, e, into);
    }
    OwnedArray<BackEnd::InstructionOperand> operands;
    for (Expression argument : e.arguments())
        operands.append({.type = type_of(argument.type()),
                         .constant = lowering.constant(argument)});
    auto made = lowering.back_end.stencil(builtin.spelling, type_of(e.type()),
                                          operands, *lowering.building);
    if (!made)
        return refuse(e, "lowering this builtin");
    if (made->op.kind != ::codegen::X86Operator::Kind::None)
        return machine_operator(e, made->op, into);
    if (auto value = mask_operator(builtin.spelling, e))
        return *value;
    return stencil(e, *made, into);
}

/* the general register's scalar that has the bits of mask e */
X86Builtins::Scalar X86Builtins::mask_scalar(Expression e) const
{
    if (lowering.context.layout(e.type())->size == 8)
        return Scalar::U64;
    return Scalar::U32;
}

/* the operations on masks (the k instructions) and on the bits of general
   registers: an integer's; none: `name` is no such builtin */
Optional<X86Builtins::Value> X86Builtins::mask_operator(const char *name,
                                                        Expression e)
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
        return none_value;
    name += prefix.size();
    Optional<MaskOperation> operation;
    for (const MaskOperator &known : operators)
        if (!operation && !strncmp(name, known.name, strlen(known.name)))
            operation = known.operation;
    if (!operation)
        return none_value;
    std::array<Value, 2> x;
    uint32_t i = 0;
    uint32_t width = 0;
    for (Expression argument : e.arguments()) {
        auto from = lowering.scalar_of(argument.type());
        if (!from || i == x.size())
            return none_value;
        if (!i)
            width = scalar_bytes(*from) * 8;
        i++;
    }
    /* (the zeros of a word are its own: the instruction of 16 bits) */
    if ((*operation == MaskOperation::LeadingZeros ||
         *operation == MaskOperation::TrailingZeros) &&
        width < 32)
        return none_value;
    /* (the bits above a mask's lanes are clear) */
    Scalar bits = Scalar::U32;
    if (width == 64)
        bits = Scalar::U64;
    i = 0;
    for (Expression argument : e.arguments())
        x[i++] = b.convert(lowering.expression(argument, b),
                           *lowering.scalar_of(argument.type()), bits);
    const vir::Type type = scalar_type(bits);
    const auto op = [&](Binary o, Value l, Value r) {
        return b.binary(o, l, r, false, false);
    };
    Value all = b.integer(type, static_cast<int64_t>(~0ULL >> (64 - width)));
    Value zero = b.integer(type, 0);
    const Scalar to = *lowering.scalar_of(e.type());
    const auto result = [&](Value value) { return b.convert(value, bits, to); };
    const auto general = [&](const char *mnemonic) {
        uint32_t code = 0;
        if (!::codegen::x64_operator_named(mnemonic, -1, &code))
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
        auto by_constant = lowering.constant(*std::next(e.arguments().begin()));
        if (!by_constant)
            return refuse(e, "a mask's shift by no constant");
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
    return none_value;
}

/* the accumulator updated with the low 1, 2, 4 or 8 bytes of the data (a
   CRC32C) */
X86Builtins::Value X86Builtins::checksum(Expression e)
{
    /* (clang refuses the call without the feature, which sse4.2 implies and
       crc32intrin.h's functions have alone) */
    if (!lowering.back_end.has_x86_feature(*lowering.building, "crc32"))
        return refuse(e, "a crc32 builtin in a function without the crc32 "
                         "target feature");
    Type data = (*std::next(e.arguments().begin())).type();
    auto width_log2 = static_cast<uint32_t>(
        std::countr_zero(scalar_bytes(*lowering.scalar_of(data))));
    std::array<Value, 2> wide;
    uint32_t i = 0;
    for (Expression argument : e.arguments())
        wide[i++] =
            b.convert(lowering.expression(argument, b),
                      *lowering.scalar_of(argument.type()), Scalar::U64);
    return b.convert(b.crc32c(wide[0], wide[1], width_log2), Scalar::U64,
                     *lowering.scalar_of(e.type()));
}

/* carry in, x, y, the sum's address: the carry out */
X86Builtins::Value X86Builtins::add_carry(Expression e)
{
    std::array<Value, 4> v;
    uint32_t i = 0;
    for (Expression argument : e.arguments())
        v[i++] = lowering.expression(argument, b);
    Value carry =
        b.compare(Compare::Ne, v[0], b.integer(vir::Type::I32, 0), false);
    Value sum = b.binary(Binary::Add, v[1], v[2], false, false);
    Value first = b.compare(Compare::Lt, sum, v[1], false);
    Value total =
        b.binary(Binary::Add, sum, b.convert(carry, Scalar::U32, Scalar::U64),
                 false, false);
    Value second = b.compare(Compare::Lt, total, sum, false);
    b.store({.address = v[3], .scalar = Scalar::U64, .align = 8}, total);
    return b.binary(Binary::Or, first, second, false, false);
}

Optional<X86Builtins::Value>
X86Builtins::generic(const char *name, Expression e, Optional<Value> into)
{
    if (lowering.back_end.target() != vir::Target::X8664linux)
        return none_value;
    OwnedArray<BackEnd::InstructionOperand> operands;
    for (Expression argument : e.arguments())
        operands.append(
            {.type = type_of(argument.type()), .constant = none_value});
    auto made =
        lowering.back_end.generic_stencil(name, operands, *lowering.building);
    if (!made)
        return none_value;
    if (made->op.kind != ::codegen::X86Operator::Kind::None)
        return machine_operator(e, made->op, into);
    return stencil(e, *made, into);
}

/* the back end's code for a builtin, which reads the operands and writes the
   result in one block: the result first, each in whole 16 bytes */
X86Builtins::Value X86Builtins::stencil(Expression e,
                                        const BackEnd::Stencil &stencil,
                                        Optional<Value> into)
{
    auto rounded = [this](Type type) {
        return (lowering.context.layout(type)->size + 15) & ~uint64_t{15};
    };
    uint64_t result_size = 0;
    if (!e.type().is_void())
        result_size = rounded(e.type());
    uint64_t size = result_size;
    uint32_t i = 0;
    for (Expression argument : e.arguments())
        if (stencil.in_block >> i++ & 1)
            size += rounded(argument.type());
    Value block = b.slot(std::max<uint64_t>(size, 16), 16);
    uint64_t at = result_size;
    i = 0;
    for (Expression argument : e.arguments()) {
        if (!(stencil.in_block >> i++ & 1))
            continue;
        Value to = b.offset(block, static_cast<int64_t>(at));
        if (argument.type().as_vector()) {
            Value held = lowering.expression(argument, b);
            auto layout = lowering.context.layout(argument.type());
            vectors.copy(to, 16, held, layout->alignment, layout->size);
        } else if (is_half(lowering.wide_kind(argument.type()))) {
            /* (a half's value is the address of its two bytes) */
            b.copy(to, 16, lowering.expression(argument, b), 2, 2);
        } else if (auto scalar = lowering.scalar_of(argument.type())) {
            b.store({.address = to, .scalar = *scalar, .align = 16},
                    lowering.expression(argument, b));
        } else {
            return refuse(e, "lowering a builtin's argument of this type");
        }
        at += rounded(argument.type());
    }
    b.stencil(stencil.record, block);
    if (e.type().is_void())
        return b.integer(vir::Type::I32, 0);
    if (is_half(lowering.wide_kind(e.type()))) {
        Value to = destination(e, into);
        b.copy(to, 2, block, 16, 2);
        return to;
    }
    if (!e.type().as_vector()) {
        auto scalar = lowering.scalar_of(e.type());
        if (!scalar)
            return refuse(e, "lowering a builtin's result of this type");
        return b.load({.address = block, .scalar = *scalar, .align = 16});
    }
    Value to = destination(e, into);
    auto layout = lowering.context.layout(e.type());
    vectors.copy(to, layout->alignment, block, 16, layout->size);
    return to;
}

/* a builtin of three operands (X86Operator::Kind::Dot) */
X86Builtins::Value X86Builtins::dot_operator(Expression e,
                                             const ::codegen::X86Operator &op,
                                             Optional<Value> into)
{
    auto layout = lowering.context.layout(e.type());
    const vir::Type type = vectors.whole_register(layout->size);
    if (type == vir::Type::Void)
        return refuse(e, "lowering an operator on this vector");
    std::array<Value, 3> given;
    uint32_t i = 0;
    for (Expression argument : e.arguments()) {
        if (i == given.size())
            break;
        if ((!i && op.mask_first) || (i == 2 && op.mask_last)) {
            auto from = lowering.scalar_of(argument.type());
            given[i++] =
                b.convert(lowering.expression(argument, b),
                          from.value_or(Scalar::I32), mask_scalar(argument));
            continue;
        }
        auto held = vectors.operand(argument);
        if (!held)
            return refuse(e, "lowering an operator on this vector");
        given[i++] = b.load_vector(held->at, type, held->align);
    }
    Value to = destination(e, into);
    b.store_vector(to,
                   b.x86_dot(type, op.code, given[op.order[0]],
                             given[op.order[1]], given[op.order[2]]),
                   layout->alignment);
    return to;
}

/* a load or store of the lanes that a mask names (X86Operator::Kind::MaskLoad
   and MaskStore) */
X86Builtins::Value X86Builtins::mask_memory(Expression e,
                                            const ::codegen::X86Operator &op,
                                            Optional<Value> into)
{
    auto argument = e.arguments().begin();
    Value address = lowering.expression(*argument, b);
    ++argument;
    auto held = vectors.operand(*argument);
    if (!held)
        return refuse(e, "lowering an operator on this vector");
    const vir::Type type = vectors.whole_register(held->size);
    if (type == vir::Type::Void)
        return refuse(e, "lowering an operator on this vector");
    Value vector = b.load_vector(held->at, type, held->align);
    ++argument;
    auto from = lowering.scalar_of((*argument).type());
    Value mask = b.convert(lowering.expression(*argument, b),
                           from.value_or(Scalar::I32), mask_scalar(*argument));
    if (op.kind == ::codegen::X86Operator::Kind::MaskStore) {
        b.x86_mask_store(op.code, address, vector, mask);
        return {};
    }
    Value to = destination(e, into);
    b.store_vector(to, b.x86_mask_load(op.code, address, vector, mask),
                   lowering.context.layout(e.type())->alignment);
    return to;
}

/* a builtin whose vectors are of several widths, a compare to a mask, or a
   vector of any value */
X86Builtins::Value X86Builtins::mixed_operator(Expression e,
                                               const ::codegen::X86Operator &op,
                                               Optional<Value> into)
{
    using Kind = ::codegen::X86Operator::Kind;
    std::array<Value, 2> given;
    uint32_t i = 0;
    /* (a gather's: the source, the address, the indices, the mask, the scale) */
    std::array<Value, 4> gather;
    if (op.kind == Kind::Gather) {
        for (Expression argument : e.arguments()) {
            if (i == gather.size())
                break;
            if (i == 1) {
                gather[i] = lowering.expression(argument, b);
            } else if (i == 2 || op.masked) {
                auto held = vectors.operand(argument);
                if (!held)
                    return refuse(e, "lowering an operator on this vector");
                gather[i] = b.load_vector(held->at,
                                          vectors.integer_register(held->size),
                                          held->align);
            }
            i++;
        }
        i = 0;
    }
    for (Expression argument : e.arguments()) {
        if (i == op.operands)
            break;
        auto held = vectors.operand(argument);
        if (!held)
            return refuse(e, "lowering an operator on this vector");
        given[op.order[i++]] = b.load_vector(
            held->at, vectors.integer_register(held->size), held->align);
    }
    if (op.operands == 1)
        given[1] = given[0];
    if (lowering.scalar_of(e.type())) {
        const Scalar bits = mask_scalar(e);
        Value made = b.x86(scalar_type(bits), given[0], given[1], op.code);
        if (!op.among)
            return made;
        Expression among = *std::next(e.arguments().begin(), op.among);
        Value mask = b.convert(
            lowering.expression(among, b),
            lowering.scalar_of(among.type()).value_or(Scalar::I32), bits);
        return b.binary(Binary::And, made, mask, false, false);
    }
    auto layout = lowering.context.layout(e.type());
    const vir::Type type = vectors.integer_register(layout->size);
    Value to = destination(e, into);
    Value made;
    /* (_mm256_undefined_ps needs AVX alone, where no register holds 32 bytes) */
    if (op.kind == Kind::Zero && type == vir::Type::Void) {
        b.fill(to, layout->alignment, 0, layout->size);
        return to;
    }
    if (op.kind == Kind::Zero)
        made = b.splat_lanes(type, b.integer(vir::Type::I64, 0));
    else if (op.kind == Kind::Gather)
        made = b.x86_gather(type, op.code, gather[2], gather[1], gather[0],
                            gather[3]);
    else
        made = b.x86(type, given[0], given[1], op.code);
    b.store_vector(to, made, layout->alignment);
    return to;
}

/* a builtin that is one x86 operator, on the whole vectors or on each 16
   bytes of them */
X86Builtins::Value
X86Builtins::machine_operator(Expression e, const ::codegen::X86Operator &op,
                              Optional<Value> into)
{
    using Kind = ::codegen::X86Operator::Kind;
    uint32_t place = 0;
    for (Expression argument : e.arguments())
        if (op.drops(place++))
            lowering.discarded(argument, b);
    if (op.kind == Kind::Dot)
        return dot_operator(e, op, into);
    if (op.kind == Kind::MaskLoad || op.kind == Kind::MaskStore)
        return mask_memory(e, op, into);
    if (op.kind == Kind::Load) {
        auto layout = lowering.context.layout(e.type());
        Value from = lowering.expression(*e.arguments().begin(), b);
        Value to = destination(e, into);
        vectors.copy(to, layout->alignment, from, 1, layout->size);
        return to;
    }
    if (op.kind == Kind::Mixed || op.kind == Kind::Gather ||
        op.kind == Kind::Zero)
        return mixed_operator(e, op, into);
    std::array<Vector, 2> x;
    uint32_t count = op.operands;
    if (op.kind == Kind::Count)
        count = 1;
    Value amount;
    uint32_t i = 0;
    for (Expression argument : e.arguments()) {
        if (i < count) {
            auto held = vectors.operand(argument);
            if (!held)
                return refuse(e, "lowering an operator on this vector");
            x[i] = *held;
        } else if (op.kind == Kind::Count && i == 1) {
            amount = b.low_lane(lowering.expression(argument, b));
        }
        i++;
    }
    if (count == 1)
        x[1] = x[0];
    else if (op.order[0])
        std::swap(x[0], x[1]);
    if (op.kind == Kind::Scalar) {
        vir::Type from = vectors.integer_register(x[0].size);
        if (from == vir::Type::Void)
            return refuse(e, "lowering an operator on this vector");
        Value l = b.load_vector(x[0].at, from, x[0].align);
        return b.x86(vir::Type::I32, l, l, op.code);
    }
    auto layout = lowering.context.layout(e.type());
    Value to = destination(e, into);
    vir::Type type = vectors.integer_register(layout->size);
    /* (vrcp14ps of a zmm register needs AVX-512F alone, and is no
       instruction on 16 bytes) */
    if (op.kind == Kind::Whole)
        type = vectors.whole_register(layout->size);
    uint64_t step = layout->size;
    if (type == vir::Type::Void) {
        type = vir::Type::I64x2;
        step = 16;
    }
    for (uint64_t at = 0; at < layout->size; at += step) {
        auto offset = static_cast<int64_t>(at);
        uint32_t align = layout->alignment;
        if (at)
            align = std::min(align, 16U);
        auto part = [&](const Vector &of) {
            uint32_t aligned = of.align;
            if (at)
                aligned = std::min(aligned, 16U);
            return b.load_vector(b.offset(of.at, offset), type, aligned);
        };
        Value l = part(x[0]);
        Value r = l;
        if (op.kind == Kind::Count)
            r = amount;
        else if (count > 1 && x[1].at.id != x[0].at.id)
            r = part(x[1]);
        b.store_vector(b.offset(to, offset), b.x86(type, l, r, op.code), align);
    }
    return to;
}

/* an instruction on general registers: its template and the registers of
   its outputs, in order rax, rdx, rcx */
struct GeneralInstruction {
    X86Operation operation;
    const char *text;
    uint8_t arguments, outputs;
    /* the template is given the address of the argument's value, or of the
       result's */
    bool by_address = false;
};

static constexpr std::array<GeneralInstruction, 11> general_instructions = {{
    {.operation = X86Operation::Pause,
     .text = "pause",
     .arguments = 0,
     .outputs = 0},
    {.operation = X86Operation::Lfence,
     .text = "lfence",
     .arguments = 0,
     .outputs = 0},
    {.operation = X86Operation::Mfence,
     .text = "mfence",
     .arguments = 0,
     .outputs = 0},
    {.operation = X86Operation::Sfence,
     .text = "sfence",
     .arguments = 0,
     .outputs = 0},
    {.operation = X86Operation::Clflush,
     .text = "clflush (%q0)",
     .arguments = 1,
     .outputs = 0},
    {.operation = X86Operation::Prefetch,
     .text = "prefetcht0 (%q0)",
     .arguments = 1,
     .outputs = 0},
    {.operation = X86Operation::PrefetchWrite,
     .text = "prefetchw (%q0)",
     .arguments = 1,
     .outputs = 0},
    {.operation = X86Operation::SetMxcsr,
     .text = "ldmxcsr (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = true},
    {.operation = X86Operation::GetMxcsr,
     .text = "stmxcsr (%q0)",
     .arguments = 0,
     .outputs = 0,
     .by_address = true},
    {.operation = X86Operation::Rdtsc,
     .text = "rdtsc",
     .arguments = 0,
     .outputs = 2},
    {.operation = X86Operation::Rdtscp,
     .text = "rdtscp",
     .arguments = 1,
     .outputs = 3},
}};

/* (SPEC-vir.md 8.6's descriptor of an asm operand: 0 a general register, 4
   a vector one, 1 << 6 | number) */
static uint32_t descriptor(uint32_t operand, uint32_t reg, uint32_t kind)
{
    return operand | reg << 8 | kind << 16;
}

Optional<X86Builtins::Value> X86Builtins::instruction(X86Operation operation,
                                                      Expression e)
{
    Optional<GeneralInstruction> found;
    for (GeneralInstruction known : general_instructions)
        if (operation == known.operation)
            found = known;
    if (!found)
        return none_value;
    /* rax, rdx, then rdtscp's rcx */
    constexpr std::array<uint32_t, 3> registers = {0, 2, 1};
    constexpr std::array<const char *, 3> constraints = {"=a", "=d", "=c"};
    bool stores = found->by_address && !found->arguments;
    /* rdtscp's argument is stored to, not read by the template */
    bool input = (found->arguments && !found->outputs) || stores;
    Value held;
    Value argument;
    if (found->arguments) {
        argument = lowering.expression(*e.arguments().begin(), b);
        held = argument;
    }
    if (found->by_address) {
        held = b.slot(4, 4);
        if (!stores)
            b.store({.address = held, .scalar = Scalar::U32, .align = 4},
                    argument);
    }
    OwnedArray<BackEnd::AssemblyOperand> operands;
    for (uint32_t i = 0; i < found->outputs; i++)
        operands.append({.name = {}, .constraint = {constraints[i], 2}});
    if (input)
        operands.append({.name = {}, .constraint = {"r", 1}});
    uint32_t statement =
        lowering.back_end.assembly({.text = {found->text, strlen(found->text)},
                                    .volatile_ = true,
                                    .extended = true,
                                    .outputs = found->outputs},
                                   operands, {}, {});
    OwnedArray<uint32_t> words;
    words.append(found->outputs);
    words.append(static_cast<uint32_t>(input));
    uint32_t clobbered = 0;
    for (uint32_t i = 0; i < found->outputs; i++) {
        words.append(descriptor(i, registers[i], 0));
        clobbered |= 1U << registers[i];
    }
    if (input) {
        words.append(0);
        words.append(held.id);
    }
    words.append(clobbered);
    words.append(0);
    vir::Type type = vir::Type::Void;
    if (found->outputs)
        type = vir::Type::Multi;
    Value made = b.inline_assembly(statement, words.data(), words.size(), type);
    if (stores)
        return b.load({.address = held, .scalar = Scalar::U32, .align = 4});
    if (!found->outputs)
        return b.integer(vir::Type::I32, 0);
    std::array<Value, 3> result;
    for (uint32_t i = 0; i < found->outputs; i++)
        result[i] = b.asm_result(made, vir::Type::I32, i);
    if (found->arguments)
        b.store({.address = argument, .scalar = Scalar::U32, .align = 4},
                result[2]);
    Value low = b.convert(result[0], Scalar::U32, Scalar::U64);
    Value high = b.convert(result[1], Scalar::U32, Scalar::U64);
    return b.binary(Binary::Or, low,
                    b.binary(Binary::Shl, high, vectors.word(32), false, false),
                    false, false);
}

/* pblendvb: the second operand's byte where the third's sign bit is set */
bool X86Builtins::blend_bytes(Expression e, Value to)
{
    uint32_t greater = 0;
    if (vectors.integer_register(16) == vir::Type::Void ||
        !::codegen::x64_operator_named("pcmpgtb", -1, &greater))
        return false;
    std::array<Value, 3> v;
    uint32_t i = 0;
    for (Expression argument : e.arguments()) {
        auto x = vectors.operand(argument);
        if (!x)
            return false;
        v[i++] = b.load_vector(x->at, vir::Type::I64x2, x->align);
    }
    Value zero = b.splat(vectors.word(0));
    Value mask = b.x86(vir::Type::I64x2, zero, v[2], greater);
    b.store_vector(to, b.bit_select(vir::Type::I64x2, mask, v[1], v[0]), 16);
    return true;
}

/* pcmp{i,e}str{i,m}: the index of the match, its mask (a vector), or the
   flag that `flag` reads */
X86Builtins::Value X86Builtins::string_compare(const char *flag, Expression e,
                                               Optional<Value> into)
{
    /* (the instruction needs sse4.2: clang refuses the call without it) */
    if (!lowering.back_end.has_x86_feature(*lowering.building, "sse4.2"))
        return refuse(e, "a string compare in a function without the sse4.2 "
                         "target feature");
    std::array<Value, 2> held;
    std::array<Value, 2> lengths;
    uint32_t vectors_read = 0;
    uint32_t lengths_read = 0;
    Optional<int64_t> control;
    uint32_t left = e.arguments().size();
    for (Expression argument : e.arguments()) {
        left--;
        if (argument.type().as_vector()) {
            auto x = vectors.operand(argument);
            if (!x)
                return refuse(e, "lowering this builtin");
            held[vectors_read++] =
                b.load_vector(x->at, vir::Type::I64x2, x->align);
        } else if (left) {
            lengths[lengths_read++] = lowering.expression(argument, b);
        } else {
            control = lowering.constant(argument);
        }
    }
    if (!control)
        return refuse(e, "a string compare of a control that is not a "
                         "constant");
    bool mask = static_cast<bool>(e.type().as_vector());
    char instruction = 'i';
    if (mask)
        instruction = 'm';
    bool explicit_lengths = lengths_read != 0;
    char length_kind = 'i';
    if (explicit_lengths)
        length_kind = 'e';
    std::array<char, 160> text = {};
    snprintf(text.data(), text.size(), "pcmp%cstr%c $%u, %%%%xmm1, %%%%xmm0%s",
             length_kind, instruction, static_cast<unsigned>(*control & 0xff),
             flag);
    /* (operand 0 is the result, a vector for the mask forms, then the
       vectors, then the lengths) */
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append({.name = {}, .constraint = {"=r", 2}, .vector = mask});
    for (uint32_t i = 0; i < 2; i++)
        operands.append({.name = {}, .constraint = {"r", 1}, .vector = true});
    for (uint32_t i = 0; i < lengths_read; i++)
        operands.append({.name = {}, .constraint = {"r", 1}});
    uint32_t statement =
        lowering.back_end.assembly({.text = {text.data(), strlen(text.data())},
                                    .volatile_ = true,
                                    .extended = true,
                                    .outputs = 1},
                                   operands, {}, {});
    /* (rax 0, rcx 1, rdx 2) */
    constexpr uint32_t rax = 0, rcx = 1, rdx = 2;
    constexpr uint32_t vector_register = 1U << 6, vector_kind = 4;
    uint32_t result_register = rcx;
    if (*flag)
        result_register = rax;
    OwnedArray<uint32_t> words;
    words.append(1);
    words.append(2 + lengths_read);
    if (mask)
        words.append(descriptor(0, vector_register, vector_kind));
    else
        words.append(descriptor(0, result_register, 0));
    words.append(descriptor(1, vector_register, vector_kind));
    words.append(held[0].id);
    words.append(descriptor(2, vector_register | 1, vector_kind));
    words.append(held[1].id);
    uint32_t clobbered = 1U << rax;
    uint32_t clobbered_vector = 0;
    if (explicit_lengths) {
        words.append(descriptor(3, rax, 0));
        words.append(lengths[0].id);
        words.append(descriptor(4, rdx, 0));
        words.append(lengths[1].id);
        clobbered |= 1U << rdx;
    }
    /* (the flag forms read the flag but the instruction writes ecx too) */
    if (mask)
        clobbered_vector |= 1U;
    else
        clobbered |= 1U << rcx;
    words.append(clobbered);
    words.append(clobbered_vector);
    vir::Type type = vir::Type::I32;
    if (mask)
        type = vir::Type::I64x2;
    Value made = b.inline_assembly(statement, words.data(), words.size(), type);
    if (!mask)
        return made;
    Value to = destination(e, into);
    b.store_vector(to, made, 16);
    return to;
}

/* pshufd, pshuflw, pshufhw, shufps and the shifts of the whole register by
   bytes: lanes of the operands, or of zero */
bool X86Builtins::shuffled(X86Operation operation, Expression e,
                           const Vector &out,
                           const VectorLowering::Operands &from,
                           uint64_t control)
{
    OwnedArray<int64_t> lanes;
    auto picked = [control](uint32_t i) {
        return static_cast<int64_t>(control >> (2 * i) & 3);
    };
    if (operation == X86Operation::ShuffleWords) {
        for (uint32_t i = 0; i < 4; i++)
            lanes.append(picked(i));
    } else if (operation == X86Operation::ShuffleLowHalves) {
        for (uint32_t i = 0; i < 4; i++)
            lanes.append(picked(i));
        for (int64_t i = 4; i < 8; i++)
            lanes.append(i);
    } else if (operation == X86Operation::ShuffleHighHalves) {
        for (int64_t i = 0; i < 4; i++)
            lanes.append(i);
        for (uint32_t i = 0; i < 4; i++)
            lanes.append(4 + picked(i));
    } else if (operation == X86Operation::ShuffleFloats) {
        for (uint32_t i = 0; i < 4; i++) {
            int64_t side = 0;
            if (i >= 2)
                side = 4;
            lanes.append(side + picked(i));
        }
    } else {
        bool left = operation == X86Operation::ShiftBytesLeft;
        if (!left && operation != X86Operation::ShiftBytesRight)
            return false;
        VectorLowering::Operands with_zero = from;
        with_zero[1].at = b.slot(16, 16);
        b.fill(with_zero[1].at, 16, 0, 16);
        auto by = static_cast<int64_t>(std::min<uint64_t>(control & 0xff, 16));
        for (int64_t i = 0; i < 16; i++) {
            int64_t lane = i + by;
            if (left)
                lane = i - by;
            /* (any zero byte will do: this one makes the result 16 bytes in a row of the two) */
            if (lane < 0 || lane > 15)
                lane = 16 + (lane & 15);
            lanes.append(lane);
        }
        return vectors.shuffle(e, out, with_zero, lanes);
    }
    return vectors.shuffle(e, out, from, lanes);
}

/* psllwi128 and the like: every lane shifted by one count */
bool X86Builtins::shifted(X86Operation operation, Expression e,
                          const Vector &out, const Vector &x)
{
    struct Shift {
        X86Operation operation;
        const char *mnemonic;
        bool left = false;
        /* the lanes' type, whose sign fills a right shift */
        Scalar lane = Scalar::U16;
    };
    static constexpr std::array<Shift, 8> shifts = {{
        {.operation = X86Operation::ShiftLeft16,
         .mnemonic = "psllw",
         .left = true},
        {.operation = X86Operation::ShiftLeft32,
         .mnemonic = "pslld",
         .left = true,
         .lane = Scalar::U32},
        {.operation = X86Operation::ShiftLeft64,
         .mnemonic = "psllq",
         .left = true,
         .lane = Scalar::U64},
        {.operation = X86Operation::ShiftRight16, .mnemonic = "psrlw"},
        {.operation = X86Operation::ShiftRight32,
         .mnemonic = "psrld",
         .lane = Scalar::U32},
        {.operation = X86Operation::ShiftRight64,
         .mnemonic = "psrlq",
         .lane = Scalar::U64},
        {.operation = X86Operation::ShiftSigned16,
         .mnemonic = "psraw",
         .lane = Scalar::I16},
        {.operation = X86Operation::ShiftSigned32,
         .mnemonic = "psrad",
         .lane = Scalar::I32},
    }};
    Optional<Shift> found;
    for (Shift known : shifts)
        if (operation == known.operation)
            found = known;
    if (!found)
        return false;
    Expression count = *std::next(e.arguments().begin());
    /* (a count past the lane's width is one for the instruction too) */
    int constant_count = -1;
    if (auto known = lowering.constant(count)) {
        constant_count = 255;
        if (*known >= 0 && *known < 255)
            constant_count = static_cast<int>(*known);
    }
    uint32_t code = 0;
    if (vectors.integer_register(16) != vir::Type::Void &&
        ::codegen::x64_operator_named(found->mnemonic, constant_count, &code)) {
        Value v = b.load_vector(x.at, vir::Type::I64x2, x.align);
        Value second = v;
        if (constant_count < 0)
            second = b.low_lane(lowering.expression(count, b));
        b.store_vector(out.at, b.x86(vir::Type::I64x2, v, second, code),
                       out.align);
        return true;
    }
    return vectors.refuse(e, "lowering this shift of a vector");
}

/* cvttps2dq, cvttpd2dq: toward zero; a value out of range or a NaN is the
   integer indefinite value; the lanes past x's are zero */
void X86Builtins::to_integers(const Vector &out, const Vector &x)
{
    vir::Type from = scalar_type(x.lane);
    double below = -2147483904.0;
    if (x.lane == Scalar::F64)
        below = -2147483649.0;
    for (uint32_t i = 0; i < out.lanes; i++) {
        if (i >= x.lanes) {
            vectors.store(out, i, b.integer(vir::Type::I32, 0));
            continue;
        }
        Value v = vectors.load(x, i);
        Value above = b.compare(Compare::Gt, v, b.floating(from, below), true);
        Value under =
            b.compare(Compare::Lt, v, b.floating(from, 2147483648.0), true);
        Value in = b.binary(Binary::And, above, under, false, false);
        vectors.store(
            out, i,
            vectors.choose(in, b.convert(v, x.lane, Scalar::I32),
                           b.integer(vir::Type::I32,
                                     std::numeric_limits<int32_t>::min())));
    }
}

/* maxps and minps, the second operand's lane where the comparison is false
   (or with a NaN); cmpnleps, a mask */
void X86Builtins::compared(X86Operation operation, const Vector &out,
                           const Vector &x, const Vector &y)
{
    Compare c = Compare::Gt;
    if (operation == X86Operation::MinFloats)
        c = Compare::Lt;
    else if (operation == X86Operation::NotLessEqual)
        c = Compare::Le;
    Vector to = out;
    to.lane = Scalar::I32;
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value p = vectors.load(x, i);
        Value q = vectors.load(y, i);
        Value truth = b.compare(c, p, q, true);
        if (operation == X86Operation::NotLessEqual)
            vectors.store(
                to, i,
                b.binary(Binary::Xor, vectors.mask(truth, Scalar::I32),
                         b.integer(vir::Type::I32, -1), false, false));
        else
            vectors.store(to, i,
                          vectors.choose(truth, b.bitcast(p, vir::Type::I32),
                                         b.bitcast(q, vir::Type::I32)));
    }
}

X86Builtins::Value X86Builtins::lanes(X86Operation operation, Expression e,
                                      Optional<Value> into)
{
    bool extract = operation == X86Operation::ExtractLane;
    bool insert = operation == X86Operation::InsertLane;
    bool converts = operation == X86Operation::ToIntegers;
    bool compares = false;
    bool shuffles = false;
    switch (operation) {
    case X86Operation::ShuffleWords:
    case X86Operation::ShuffleLowHalves:
    case X86Operation::ShuffleHighHalves:
    case X86Operation::ShuffleFloats:
    case X86Operation::ShiftBytesLeft:
    case X86Operation::ShiftBytesRight:
        shuffles = true;
        break;
    case X86Operation::MaxFloats:
    case X86Operation::MinFloats:
    case X86Operation::NotLessEqual:
        compares = true;
        break;
    default:
        break;
    }
    VectorLowering::Operands from;
    uint32_t count = 0;
    Optional<Expression> last;
    Optional<Value> inserted;
    for (Expression argument : e.arguments()) {
        if (argument.type().as_vector()) {
            auto held = vectors.operand(argument);
            if (!held)
                return refuse(e, "lowering an operator on this vector");
            from[count++] = *held;
            continue;
        }
        if (insert && !inserted)
            inserted = lowering.expression(argument, b);
        last = argument;
    }
    if (count == 1)
        from[1] = from[0];
    uint64_t control = 0;
    if (extract || insert || shuffles) {
        auto known = lowering.constant(*last);
        if (!known)
            return refuse(e, "a lane builtin whose lane is not a constant");
        control = static_cast<uint64_t>(*known);
    }
    if (extract)
        return vectors.load(from[0], control & (from[0].lanes - 1));
    Value to = destination(e, into);
    if (operation == X86Operation::Undefined) {
        b.fill(to, 16, 0, 16);
        return to;
    }
    auto made = vectors.vector(e.type(), to);
    if (!made)
        return refuse(e, "lowering an operator on this vector");
    const Vector &out = *made;
    if (insert) {
        vectors.copy(out.at, out.align, from[0].at, from[0].align, out.size);
        vectors.store(out, control & (out.lanes - 1), *inserted);
        return to;
    }
    if (converts)
        to_integers(out, from[0]);
    else if (compares)
        compared(operation, out, from[0], from[1]);
    else if (!shuffled(operation, e, out, from, control) &&
             !shifted(operation, e, out, from[0]))
        return refuse(e, "lowering this builtin");
    return to;
}

} // namespace cplusplus::sema2

} // extern "C++"
