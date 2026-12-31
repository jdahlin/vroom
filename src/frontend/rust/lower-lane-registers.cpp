/*
 * lower-lane-registers.cpp: core::intrinsics::simd in whole registers, by what
 * the back end has for vector operators (codegen/lane-operations.h).  Each of
 * them builds nothing where it has no instruction, and lower-vectors.cpp goes
 * lane by lane.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

using codegen::gen::LaneOperand;
using codegen::gen::X64LaneOperations;

uint32_t CrateLowering::constant_words(const uint32_t *words, uint32_t count)
{
    constexpr uint32_t align = 64, size = sizeof(uint32_t);
    StaticData data = {};
    data.bytes.resize(uint64_t{count} * size);
    for (uint32_t i = 0; i < count; i++)
        write_bytes(data, uint64_t{i} * size, words[i], size);
    return constant_data(data, align);
}

/* (VIR's interpreter, which evaluates a constant, has no instructions of one
   CPU) */
VectorRegisters FunctionLowering::vector_registers()
{
    VectorRegisters has;
    if (!notes_places && instance && !instance->is_by_lanes &&
        b.targets_x86_64()) {
        Symbol own = instance->symbol;
        if (!own)
            own = instance->tracked_symbol;
        if (own)
            has = crate.object.vector_registers(own);
    }
    return has;
}

X64LaneOperations FunctionLowering::lane_registers()
{
    const VectorRegisters has = vector_registers();
    return {b,    crate, has.bytes, has.integer_bytes, has.has_byte_shuffle,
            false};
}

static LaneOperand operand(Program &program, Type *vector, Value address)
{
    return {.address = address, .align = program.layout_of(vector).align};
}

/* the lanes of x where the mask is set, of y elsewhere: y ^ ((x ^ y) & mask),
   as a mask's lanes are all ones or zeros */
bool FunctionLowering::select_in_registers(const SignatureTypes &signature,
                                           const Value *arguments, Value into)
{
    Type *t = signature.result;
    const uint64_t size = program.layout_of(t).size;
    if (program.layout_of(signature.parameters[0]).size != size ||
        size % sizeof(uint64_t))
        return false;
    const uint64_t count = size / sizeof(uint64_t);
    X64LaneOperations has = lane_registers();
    const LaneOperand mask =
        operand(program, signature.parameters[0], arguments[0]);
    const LaneOperand x = operand(program, t, arguments[1]);
    const LaneOperand y = operand(program, t, arguments[2]);
    const LaneOperand part = operand(program, t, slot_of(t));
    const LaneOperand out = operand(program, t, into);
    constexpr Scalar word = Scalar::U64;
    return has.binary(part, Binary::Xor, word, count, x, y) &&
           has.binary(part, Binary::And, word, count, part, mask) &&
           has.binary(out, Binary::Xor, word, count, part, y);
}

/* the lanes' numbers, a constant that is known as the call is made; false: it
   is not */
bool FunctionLowering::shuffle_numbers(const SignatureTypes &signature,
                                       OwnedArray<uint32_t> &out)
{
    if (!call_made || call_made->items.count != 3 ||
        call_made->items[2]->kind != Expression::Kind::Constant)
        return false;
    StaticData data = {};
    resize_to_zeros(data, program.layout_of(signature.parameters[2]).size);
    if (!crate.copy_constant(crate.symbol_named(*call_made->items[2]), data, 0))
        return false;
    const uint64_t count = lanes_of(signature.parameters[2], {}).count;
    for (uint64_t i = 0; i < count; i++)
        out.push_back(static_cast<uint32_t>(number_of(
            data.bytes.data() + i * sizeof(uint32_t), sizeof(uint32_t))));
    return true;
}

bool FunctionLowering::shuffle_in_registers(const SignatureTypes &signature,
                                            const OwnedArray<uint32_t> &numbers,
                                            const Value *arguments, Value into)
{
    const Lanes x = lanes_of(signature.parameters[0], {});
    const Lanes to = lanes_of(signature.result, {});
    if (numbers.empty() || to.count > X64LaneOperations::SHUFFLE_LANES_MAX)
        return false;
    std::array<int32_t, X64LaneOperations::SHUFFLE_LANES_MAX> from{};
    for (uint64_t i = 0; i < to.count; i++)
        from[i] = static_cast<int32_t>(numbers[i]);
    X64LaneOperations has = lane_registers();
    return has.shuffle(operand(program, signature.result, into),
                       static_cast<uint32_t>(x.size),
                       static_cast<uint32_t>(to.count), from.data(),
                       operand(program, signature.parameters[0], arguments[0]),
                       operand(program, signature.parameters[1], arguments[1]),
                       x.count * x.size);
}

/* (a run at compile time has another instance of the function) */
void FunctionLowering::done_in_registers()
{
    if (instance->function->is_constant)
        crate.has_other_in_constant(instance,
                                    program.types.by_lanes(*instance));
}

/* each lane's sign, the first in the lowest bit; id 0: there is no instruction
   for it */
Value FunctionLowering::bits_in_registers(const Lanes &mask, Type *made)
{
    VectorRegisters has = vector_registers();
    const uint64_t size = mask.count * mask.size;
    const char *name = "";
    if (mask.size == 1)
        name = "pmovmskb";
    else if (mask.size == sizeof(uint32_t))
        name = "movmskps";
    else if (mask.size == sizeof(uint64_t))
        name = "movmskpd";
    uint32_t widest = has.integer_bytes;
    if (mask.size > 1)
        widest = has.bytes;
    uint32_t code = 0;
    constexpr uint64_t one = 16, wide = 32;
    if ((size != one && size != wide) || size > widest ||
        !made->is(Type::Kind::Integer) ||
        !codegen::x64_operator_named(name, -1, &code))
        return {};
    vir::Type t = vir::Type::I64x2;
    if (size == wide)
        t = vir::Type::I64x4;
    const Value v = b.load_vector(mask.address, t, static_cast<uint32_t>(size));
    done_in_registers();
    return convert_number(b.x86(vir::Type::I32, v, v, code), types.u32, made);
}

/* what an operator of each lane is there */
static bool binary_of(const LaneIntrinsic &row, Binary &op)
{
    switch (row.does) {
    case OnLanes::And:
        op = Binary::And;
        return true;
    case OnLanes::Or:
        op = Binary::Or;
        return true;
    case OnLanes::Xor:
        op = Binary::Xor;
        return true;
    case OnLanes::Each:
        break;
    default:
        return false;
    }
    switch (row.each) {
    case Intrinsic::WrappingAdd:
        op = Binary::Add;
        return true;
    case Intrinsic::WrappingSubtract:
        op = Binary::Sub;
        return true;
    case Intrinsic::WrappingMultiply:
        op = Binary::Mul;
        return true;
    case Intrinsic::Divide:
        op = Binary::Div;
        return true;
    case Intrinsic::ShiftLeft:
        op = Binary::Shl;
        return true;
    case Intrinsic::ShiftRight:
        op = Binary::Shr;
        return true;
    default:
        return false;
    }
}

static bool compare_of(OnLanes does, Compare &how)
{
    switch (does) {
    case OnLanes::Equal:
        how = Compare::Eq;
        return true;
    case OnLanes::NotEqual:
        how = Compare::Ne;
        return true;
    case OnLanes::Less:
        how = Compare::Lt;
        return true;
    case OnLanes::LessEqual:
        how = Compare::Le;
        return true;
    case OnLanes::Greater:
        how = Compare::Gt;
        return true;
    case OnLanes::GreaterEqual:
        how = Compare::Ge;
        return true;
    default:
        return false;
    }
}

bool FunctionLowering::works_in_registers(const LaneIntrinsic &row,
                                          const SignatureTypes &signature,
                                          const Value *arguments, Value into)
{
    if (row.does == OnLanes::Select)
        return select_in_registers(signature, arguments, into);
    if (row.does == OnLanes::Shuffle) {
        OwnedArray<uint32_t> numbers;
        return shuffle_numbers(signature, numbers) &&
               shuffle_in_registers(signature, numbers, arguments, into);
    }
    const Lanes to = lanes_of(signature.result, {});
    /* (a lane of 16 bytes is no register's) */
    if (!to.count || to.element->is_wide() || to.element->is_quad() ||
        (to.element->is_half() && row.does != OnLanes::Splat))
        return false;
    X64LaneOperations has = lane_registers();
    const LaneOperand out = operand(program, signature.result, into);
    if (row.does == OnLanes::Splat)
        return is_arithmetic(*to.element) &&
               has.splat(out, scalar_of(*to.element), to.count, arguments[0]);
    const Lanes from = lanes_of(signature.parameters[0], {});
    if (!from.count || from.count != to.count ||
        !is_arithmetic(*from.element) || from.element->is_half() ||
        from.element->is_wide() || from.element->is_quad())
        return false;
    const Scalar s = scalar_of(*from.element);
    const LaneOperand x =
        operand(program, signature.parameters[0], arguments[0]);
    if (row.does == OnLanes::Negate)
        return has.negate(out, s, to.count, x);
    if (row.does == OnLanes::Cast)
        /* (a float that does not fit is the nearest integer, in Rust) */
        return !from.element->is(Type::Kind::Float) &&
               is_arithmetic(*to.element) &&
               has.convert(out, scalar_of(*to.element), to.count, x, s);
    if (signature.parameters.count != 2)
        return false;
    const LaneOperand y =
        operand(program, signature.parameters[1], arguments[1]);
    Compare how = Compare::Eq;
    if (compare_of(row.does, how))
        return to.size == from.size && has.compare(out, how, s, to.count, x, y);
    Binary op = Binary::Add;
    return binary_of(row, op) && has.binary(out, op, s, to.count, x, y);
}

/* false: nothing is built */
bool FunctionLowering::lanes_in_registers(const LaneIntrinsic &row,
                                          const SignatureTypes &signature,
                                          const Value *arguments, Value into)
{
    if (!works_in_registers(row, signature, arguments, into))
        return false;
    done_in_registers();
    return true;
}

} // namespace rust

} // extern "C++"
