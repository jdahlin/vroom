/*
 * static-data.cpp: [impl.clang] the bytes of an object of static storage
 * duration that no constant expression initializes, when every part of its
 * initializer folds (evaluator.h, EvaluationPurpose::StaticData).
 */
#include "common/softfloat.h"
#include <string.h>
#include "../../model/subobject-initializers.h"
#include "evaluator.h"
#include "subobject.h"

namespace cplusplus::sema2
{

/* [impl.clang], [basic.start.static] */
bool Evaluator::static_data(Expression init, Type type, StaticBytes &made)
{
    auto layout = context.layout(type);
    if (!layout)
        return false;
    uint64_t size =
        std::max(layout->size, context.flexible_extent(type, init).value_or(0));
    made.bytes.clear();
    made.bytes.resize(size);
    memset(made.bytes.data(), 0, size);
    made.addresses.clear();
    return fold_part(init, type, 0, made);
}

/* the element of `size` bytes at `offset`, whose addresses are those from
   `first`, `count` times again after itself: folded once, for the elements past
   the initializers may be millions */
static void repeat(StaticBytes &made, uint64_t offset, uint64_t size,
                   uint64_t count, uint32_t first)
{
    const uint8_t *element = made.bytes.data() + offset;
    bool zeros = true;
    for (uint64_t i = 0; i < size; i++)
        zeros = zeros && !element[i];
    uint32_t last = made.addresses.size();
    if (zeros && first == last)
        return;
    for (uint64_t n = 1; n <= count; n++) {
        memcpy(made.bytes.data() + offset + n * size, element, size);
        for (uint32_t i = first; i < last; i++) {
            StaticBytes::Address address = made.addresses[i];
            address.offset += static_cast<uint32_t>(n * size);
            made.addresses.append(address);
        }
    }
}

/* [impl.clang] */
bool Evaluator::fold_part(Expression e, Type type, uint64_t offset,
                          StaticBytes &made)
{
    /* [impl.clang]: an _Atomic object's bytes are its value's */
    type = type.atomic_value();
    while (e.kind() == ExpressionKind::Conversion &&
           e.conversion() == ConversionKind::ToAtomic)
        e = e.operand();
    if (e.kind() == ExpressionKind::ValueInitialize)
        return zero_initializes(e.type());
    if (auto array = type.as_array()) {
        /* [dcl.init.string]: a literal's units, then zeros */
        Expression literal = e;
        if (literal.kind() == ExpressionKind::LvalueToRvalue)
            literal = literal.operand();
        /* (a flexible array member's elements are its initializer's) */
        if (!array->has_bound())
            array = e.type().as_array();
        if (!array || !array->has_bound())
            return false;
        if (literal.kind() == ExpressionKind::StringLiteral) {
            StringUnits units = literal.string_units();
            auto one = context.layout(array->element());
            if (!one)
                return false;
            context.write_units(units,
                                static_cast<uint32_t>(std::min<uint64_t>(
                                    units.count, array->bound())),
                                static_cast<uint32_t>(one->size),
                                made.bytes.data() + offset);
            return true;
        }
        if (e.kind() != ExpressionKind::Aggregate || !e.argument_count())
            return false;
        auto layout = context.layout(array->element());
        uint32_t given = e.argument_count();
        for (uint64_t i = 0; i < array->bound(); i++) {
            Expression element = e.argument(
                static_cast<uint32_t>(std::min<uint64_t>(i, given - 1)));
            /* (the elements past the initializers, of zeros, are there) */
            if (i >= given &&
                ((element.kind() == ExpressionKind::ValueInitialize &&
                  zero_initializes(element.type())) ||
                 (element.kind() == ExpressionKind::Literal &&
                  element.value() == ConstantValue{})))
                break;
            uint32_t addressed = made.addresses.size();
            if (!fold_part(element, array->element(), offset + i * layout->size,
                           made))
                return false;
            if (i < given)
                continue;
            repeat(made, offset + i * layout->size, layout->size,
                   array->bound() - i - 1, addressed);
            break;
        }
        return true;
    }
    auto c = type.as_class();
    if (!c)
        return fold_value(e, type, offset, made);
    if (e.kind() != ExpressionKind::Aggregate || c->key() == ClassKey::Union ||
        !c->bases().empty())
        return false;
    AggregateElements elements(*c, e);
    while (auto found = elements.next()) {
        Optional<DataMember> member = found->member;
        Expression element = found->initializer;
        uint64_t at = offset + found->offset;
        if (!member->bit_width()) {
            if (!fold_part(element, member->type(), at, made))
                return false;
            continue;
        }
        EvaluationResult bits = fold_leaf(element);
        if (bits.status != EvaluationStatus::Value)
            return false;
        set_bit_field_bits(made.bytes.data() + at, *member, bits.value.bits());
    }
    return true;
}

EvaluationResult Evaluator::fold_leaf(Expression e)
{
    memory.forget_numbers();
    Restore<EvaluationPurpose> as(purpose, EvaluationPurpose::StaticData);
    return evaluate_condition(e);
}

EvaluationResult Evaluator::fold_integer(Expression prvalue)
{
    memory.forget_numbers();
    Restore<EvaluationPurpose> as(purpose, EvaluationPurpose::StaticData);
    Restore<bool> reads(reads_floating, true);
    Restore<bool> reads_all(reads_const, true);
    Restore<bool> addresses(folds_addresses, true);
    Restore<bool> leaks(may_leak, true);
    return evaluate(prvalue);
}

/* [impl.clang]: an address stays one through conversions between pointers and
   integers as wide, and with an integer added; not through a narrower one */
Optional<Evaluator::HeldAddress> Evaluator::held_address(Expression e)
{
    auto is_word = [&](Type type) {
        return (type.as_pointer() || type.is_integral()) &&
               context.layout(type)->size == 8;
    };
    HeldAddress held{.pointer = e};
    bool as_integer = false;
    while (is_word(held.pointer.type())) {
        Expression at = held.pointer;
        as_integer = as_integer || !at.type().as_pointer();
        if (at.kind() == ExpressionKind::Conversion) {
            switch (at.conversion()) {
            case ConversionKind::Integral:
            case ConversionKind::PointerToIntegral:
            case ConversionKind::IntegralToPointer:
            case ConversionKind::Identity:
            case ConversionKind::Qualification:
            case ConversionKind::Pointer:
            case ConversionKind::PointerToVoid:
            case ConversionKind::PointerFromVoid:
                held.pointer = at.operand();
                continue;
            default:
                break;
            }
        }
        if (at.kind() != ExpressionKind::Binary || at.type().as_pointer())
            break;
        BinaryOperator op = at.binary_operator();
        if (op != BinaryOperator::Add && op != BinaryOperator::Subtract)
            break;
        /* (not the difference of two pointers) */
        if (!at.left().type().is_integral() || !at.right().type().is_integral())
            break;
        Expression number = at.right();
        EvaluationResult known = fold_leaf(number);
        held.pointer = at.left();
        if (known.status != EvaluationStatus::Value &&
            op == BinaryOperator::Add) {
            known = fold_leaf(at.left());
            held.pointer = at.right();
        }
        if (known.status != EvaluationStatus::Value)
            break;
        auto sum = static_cast<uint64_t>(held.added);
        if (op == BinaryOperator::Add)
            sum += known.value.low;
        else
            sum -= known.value.low;
        held.added = static_cast<int64_t>(sum);
    }
    if (!as_integer || !held.pointer.type().as_pointer())
        return none_value;
    return held;
}

/* [impl.clang]: a scalar of one word */
bool Evaluator::fold_value(Expression e, Type type, uint64_t offset,
                           StaticBytes &made)
{
    if (!is_scalar_value(type) ||
        has_two_words(type.atomic_value().representation()) ||
        type.as_member_pointer())
        return false;
    auto size = static_cast<uint32_t>(context.layout(type)->size);
    /* an address: a pointer's, or one converted to an integer as wide */
    Expression address = e;
    while (address.kind() == ExpressionKind::Conversion &&
           (address.conversion() == ConversionKind::Integral ||
            address.conversion() == ConversionKind::PointerToIntegral ||
            address.conversion() == ConversionKind::Identity) &&
           size == context.pointer_layout().size)
        address = address.operand();
    Expression leaf = e;
    int64_t added = 0;
    if (auto address = held_address(e)) {
        leaf = address->pointer;
        added = address->added;
    }
    EvaluationResult result = fold_leaf(leaf);
    if (result.status != EvaluationStatus::Value)
        return false;
    uint64_t held = result.value.low;
    if (leaf.type().as_pointer() || leaf.type().as_block_pointer() ||
        !leaf.is_prvalue()) {
        ConstantAddress pointed = ConstantAddress::from_value(held);
        if (auto number = number_of(pointed)) {
            held = *number + static_cast<uint64_t>(added);
        } else if (pointed.base() == Base::Object ||
                   ((pointed.base() == Base::Variable ||
                     pointed.base() == Base::Function) &&
                    context.is_imported(
                        context.declaration(pointed.declaration())))) {
            /* (an imported one's is in the import table, for code to read) */
            return false;
        } else {
            made.addresses.append({.offset = static_cast<uint32_t>(offset),
                                   .at = pointed,
                                   .where = leaf.where(),
                                   .added = added});
            return true;
        }
    } else if (is_half_format(type.representation())) {
        held = context.half_storage(held, type.representation());
    } else if (type.representation() == FundamentalType::Float) {
        /* (a float's value is kept as the double it is) */
        held = common::float_of_kept(held);
    }
    memcpy(made.bytes.data() + offset, &held, size);
    return true;
}

} // namespace cplusplus::sema2
