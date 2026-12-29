/*
 * check-lanes.cpp: what the intrinsics ask of the types they are made for,
 * which only an instance has.  Each error is rustc's E0511, where the call is.
 */
module;

#include <utility>
#include <algorithm>
#include <bit>
#include <stdint.h>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

bool is_integer(const Type &t)
{
    return t.is(Type::Kind::Integer);
}

bool is_arithmetic(const Type &t)
{
    return is_integer(t) || t.is(Type::Kind::Float);
}

bool FunctionLowering::refuse_intrinsic(const char *why)
{
    unit.error(calling, "E0511", "invalid monomorphization: %s", why);
    return false;
}

/* what an operation on each lane is there for */
static bool works_on(const LaneIntrinsic &row, const Type &element)
{
    switch (row.does) {
    case OnLanes::And:
    case OnLanes::Or:
    case OnLanes::Xor:
    case OnLanes::FunnelLeft:
    case OnLanes::FunnelRight:
        return is_integer(element);
    case OnLanes::Negate:
        return is_arithmetic(element);
    case OnLanes::Library:
        return element.is(Type::Kind::Float);
    case OnLanes::Each:
        break;
    default:
        return true;
    }
    switch (row.each) {
    case Intrinsic::ShiftLeft:
    case Intrinsic::ShiftRight:
    case Intrinsic::SaturatingAdd:
    case Intrinsic::SaturatingSubtract:
    case Intrinsic::SwapBytes:
    case Intrinsic::ReverseBits:
    case Intrinsic::LeadingZeros:
    case Intrinsic::TrailingZeros:
    case Intrinsic::CountOnes:
        return is_integer(element);
    case Intrinsic::Lesser:
    case Intrinsic::Greater:
    case Intrinsic::Absolute:
    case Intrinsic::SquareRoot:
        return element.is(Type::Kind::Float);
    case Intrinsic::Same:
        return true;
    default:
        return is_arithmetic(element);
    }
}

/* t holds a bit for each of count lanes: an integer, or bytes */
static bool holds_bits(const Type &t, uint64_t count)
{
    constexpr uint64_t byte_bits = 8;
    const uint64_t bytes = (count + byte_bits - 1) / byte_bits;
    if (t.is(Type::Kind::Array))
        return is_integer(*t.element) && t.element->bits == byte_bits &&
               !t.element->is_signed && t.length == bytes;
    return is_integer(t) && !t.is_signed && !t.is_size &&
           t.bits == byte_bits * std::bit_ceil(bytes);
}

/* the operands that go to memory: values, an address of each or of all, and
   which are */
bool FunctionLowering::memory_fits(const LaneIntrinsic &row,
                                   const SignatureTypes &signature)
{
    const bool is_masked =
        row.does == OnLanes::MaskedLoad || row.does == OnLanes::MaskedStore;
    const bool is_written =
        row.does == OnLanes::Scatter || row.does == OnLanes::MaskedStore;
    uint32_t values_at = 0, mask_at = 2;
    if (is_masked)
        std::swap(values_at, mask_at);
    const Lanes values = lanes_of(signature.parameters[values_at], {});
    const Lanes mask = lanes_of(signature.parameters[mask_at], {});
    if (!values.count || !mask.count)
        return refuse_intrinsic("expected a SIMD input type");
    const Type *address = signature.parameters[1];
    if (!is_masked) {
        const Lanes addresses = lanes_of(signature.parameters[1], {});
        if (addresses.count != values.count)
            return refuse_intrinsic("expected as many addresses as values");
        address = addresses.element;
    }
    if (mask.count != values.count)
        return refuse_intrinsic("expected as many values as the mask has");
    if (!address->is(Type::Kind::Pointer) ||
        address->element != values.element ||
        (is_written && !notes_places && !address->is_mutable))
        return refuse_intrinsic("expected the second argument to be of "
                                "pointers to the element type of the values");
    if (!is_integer(*mask.element))
        return refuse_intrinsic("expected mask element type to be an integer");
    return true;
}

bool FunctionLowering::shuffle_fits(const Lanes &x,
                                    const SignatureTypes &signature)
{
    const Lanes to = lanes_of(signature.result, {});
    const Lanes numbers = lanes_of(signature.parameters[2], {});
    if (!numbers.count || !is_integer(*numbers.element) ||
        numbers.element->is_signed || numbers.size != sizeof(uint32_t))
        return refuse_intrinsic("simd_shuffle index must be a SIMD vector of "
                                "`u32`");
    if (!to.count)
        return refuse_intrinsic("expected a SIMD return type");
    if (to.count != numbers.count)
        return refuse_intrinsic("expected a return type of the index's length");
    if (to.element != x.element)
        return refuse_intrinsic("expected the return element type to be the "
                                "input's");
    return true;
}

bool FunctionLowering::reduction_fits(const LaneIntrinsic &row, const Lanes &x,
                                      const Type *made)
{
    const bool is_mask =
        row.does == OnLanes::ReduceAll || row.does == OnLanes::ReduceAny;
    const bool is_of_bits = is_mask || row.does == OnLanes::ReduceAnd ||
                            row.does == OnLanes::ReduceOr ||
                            row.does == OnLanes::ReduceXor;
    if (!is_mask && made != x.element)
        return refuse_intrinsic("expected the return type to be the input's "
                                "element");
    if (!is_arithmetic(*x.element) || (is_of_bits && !is_integer(*x.element)))
        return refuse_intrinsic("unsupported reduction of this element type");
    return true;
}

/* a lane's number that is known is of a lane there is */
bool FunctionLowering::numbers_fit(const LaneIntrinsic &row,
                                   const SignatureTypes &signature,
                                   const Value *arguments)
{
    const uint64_t count = lanes_of(signature.parameters[0], {}).count;
    uint64_t number = 0;
    if ((row.does == OnLanes::Extract || row.does == OnLanes::Insert) &&
        b.constant_bits(arguments[1], number) && number >= count)
        return refuse_intrinsic("SIMD index is out of bounds");
    OwnedArray<uint32_t> numbers;
    if (row.does != OnLanes::Shuffle || !shuffle_numbers(signature, numbers))
        return true;
    for (const uint32_t of : numbers)
        if (of >= 2 * count)
            return refuse_intrinsic("SIMD index is out of bounds");
    return true;
}

/* whether the types that `definition`, one of simd_'s, is made for are what
   it is there for; else that is said */
bool FunctionLowering::lanes_fit(const LaneIntrinsic &row,
                                 const SignatureTypes &signature)
{
    const Type *made = signature.result;
    const Lanes to = lanes_of(signature.result, {});
    if (row.does == OnLanes::Splat) {
        if (!to.count || signature.parameters[0] != to.element)
            return refuse_intrinsic("expected a SIMD return type of this "
                                    "element");
        return true;
    }
    if (row.does == OnLanes::SelectBits) {
        if (!to.count)
            return refuse_intrinsic("expected a SIMD input type");
        if (!holds_bits(*signature.parameters[0], to.count))
            return refuse_intrinsic("invalid bitmask");
        return true;
    }
    const Lanes x = lanes_of(signature.parameters[0], {});
    if (!x.count)
        return refuse_intrinsic("expected a SIMD input type");
    switch (row.does) {
    case OnLanes::Extract:
        if (made != x.element)
            return refuse_intrinsic("expected the return type to be the "
                                    "input's element");
        return true;
    case OnLanes::Insert:
        if (signature.parameters[2] != x.element)
            return refuse_intrinsic("expected the inserted type to be the "
                                    "input's element");
        return true;
    case OnLanes::Shuffle:
        return shuffle_fits(x, signature);
    case OnLanes::Gather:
    case OnLanes::Scatter:
    case OnLanes::MaskedLoad:
    case OnLanes::MaskedStore:
        return memory_fits(row, signature);
    case OnLanes::Bitmask:
        if (!holds_bits(*made, x.count))
            return refuse_intrinsic("this type is not the bitmask of the "
                                    "input");
        return true;
    case OnLanes::ReduceAdd:
    case OnLanes::ReduceMultiply:
    case OnLanes::ReduceLesser:
    case OnLanes::ReduceGreater:
    case OnLanes::ReduceAnd:
    case OnLanes::ReduceOr:
    case OnLanes::ReduceXor:
    case OnLanes::ReduceAll:
    case OnLanes::ReduceAny:
        return reduction_fits(row, x, made);
    default:
        break;
    }
    if (!to.count)
        return refuse_intrinsic("expected a SIMD return type");
    if (to.count != x.count)
        return refuse_intrinsic("expected a return type with as many elements "
                                "as the input type has");
    if (row.does == OnLanes::Select && !is_integer(*x.element))
        return refuse_intrinsic("expected mask element type to be an integer");
    if (!works_on(row, *x.element))
        return refuse_intrinsic("unsupported operation on this element type");
    return true;
}

/* an atomic operation is on an integer or a pointer that is one register */
bool FunctionLowering::atomic_fits(const Type &t)
{
    if (is_integer(t) || t.is(Type::Kind::Function) ||
        ((t.is(Type::Kind::Pointer) || t.is(Type::Kind::Reference)) &&
         !program.unsized_tail(t.element)))
        return true;
    return refuse_intrinsic("expected basic integer or pointer type");
}

} // namespace rust

} // extern "C++"
