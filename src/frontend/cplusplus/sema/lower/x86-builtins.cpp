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

namespace cplusplus::sema
{

using codegen::gen::is_half;
using codegen::gen::scalar_type;
using codegen::gen::WideKind;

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

X86Builtins::Value X86Builtins::call(Expression e, Optional<Value> into)
{
    const BuiltinDescriptor &builtin = *e.called().builtin_descriptor();
    switch (builtin.x86) {
    case X86Operation::None:
        break;
    case X86Operation::Crc32: {
        /* (clang refuses the call without the feature, which sse4.2 implies
           and crc32intrin.h's functions have alone) */
        if (!lowering.back_end.has_x86_feature(*lowering.building, "crc32"))
            return refuse(e, "a crc32 builtin in a function without the crc32 "
                             "target feature");
        CalledBuiltin call(lowering, b, e, into);
        return code().checksum(call);
    }
    case X86Operation::AddCarry:
        return add_carry(e);
    /* (no code here uses the x87 registers MMX shares) */
    case X86Operation::Emms:
        return b.integer(vir::Type::I32, 0);
    case X86Operation::BlendBytes: {
        CalledBuiltin call(lowering, b, e, into);
        if (auto blended = code().blend_bytes(call))
            return *blended;
        return refuse(e, "lowering this builtin");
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
        if (auto read = instruction(builtin.x86, e))
            return *read;
        return lanes(builtin.x86, e, into);
    }
    CalledBuiltin call(lowering, b, e, into);
    auto known = lowering.back_end.x86_builtin(builtin.spelling, call,
                                               *lowering.building);
    if (!known)
        return refuse(e, "lowering this builtin");
    return made(e, *known, call);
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
    CalledBuiltin call(lowering, b, e, into);
    if (!call.count())
        return none_value;
    Type lane = (*e.arguments().begin()).type();
    uint32_t lanes = 1;
    const auto vector = lane.as_vector();
    if (vector) {
        lane = vector->element();
        lanes = vector->lanes();
    }
    const auto scalar = lowering.scalar_of(lane);
    const auto bytes =
        static_cast<uint32_t>(lowering.context.layout(lane)->size);
    auto known = lowering.back_end.x86_elementwise(
        name, {.bytes = lanes * bytes, .is_vector = vector.has_value()}, bytes,
        scalar && !codegen::gen::scalar_is_float(*scalar), call.count(),
        *lowering.building);
    /* (an operation on wider vectors than the function has registers for is done in parts) */
    if (!known ||
        known->code.problem == ::codegen::X86StencilCode::Problem::Feature)
        return none_value;
    return made(e, *known, call);
}

/* the code of a builtin of the back end's; what clang says when there is none,
   and then there is no function */
X86Builtins::Value
X86Builtins::made(Expression e, const codegen::gen::X86BuiltinMeaning &meaning,
                  CalledBuiltin &call)
{
    using Problem = ::codegen::X86StencilCode::Problem;
    if (auto value = code().call(call, meaning))
        return *value;
    const char *name = meaning.name;
    Context &context = lowering.context;
    switch (meaning.code.problem) {
    case Problem::None:
        return refuse(e, "lowering a builtin on operands of these types");
    case Problem::Feature:
        context.ill_formed(e.where(), "expr.call",
                           "'{}' needs target feature {}", name,
                           meaning.code.feature);
        break;
    case Problem::NotConstant:
        context.ill_formed(e.where(), "expr.call",
                           "argument to '{}' must be a constant integer", name);
        break;
    case Problem::OutOfRange:
        context.ill_formed(e.where(), "expr.call",
                           "constant argument to '{}' is out of range", name);
        break;
    }
    lowering.failed = true;
    return b.integer(vir::Type::I32, 0);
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

/* the builtins that are no instruction: a lane read or written, and a vector
   of any value */
X86Builtins::Value X86Builtins::lanes(X86Operation operation, Expression e,
                                      Optional<Value> into)
{
    if (operation == X86Operation::Undefined) {
        Value to = destination(e, into);
        b.fill(to, 16, 0, 16);
        return to;
    }
    auto argument = e.arguments().begin();
    auto from = vectors.operand(*argument);
    if (!from)
        return refuse(e, "lowering an operator on this vector");
    ++argument;
    Value inserted;
    if (operation == X86Operation::InsertLane) {
        inserted = lowering.expression(*argument, b);
        ++argument;
    }
    auto lane = lowering.constant(*argument);
    if (!lane)
        return refuse(e, "a lane builtin whose lane is not a constant");
    const uint64_t at = static_cast<uint64_t>(*lane) & (from->lanes - 1);
    if (operation == X86Operation::ExtractLane)
        return vectors.load(*from, at);
    Value to = destination(e, into);
    auto out = vectors.vector(e.type(), to);
    if (!out)
        return refuse(e, "lowering an operator on this vector");
    vectors.copy(out->at, out->align, from->at, from->align, out->size);
    vectors.store(*out, at, inserted);
    return to;
}

} // namespace cplusplus::sema

} // extern "C++"
