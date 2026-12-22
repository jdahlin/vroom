/*
 * static-data.cpp: [impl.clang] the bytes of an object of static storage
 * duration that no constant expression initializes, when every part of its
 * initializer folds (evaluator.h, EvaluationPurpose::StaticData).
 */
#include <string.h>
#include "evaluator.h"

namespace cplusplus::sema2
{

/* [dcl.init]/6: zero-initialized, an object of `type` is all zero bytes
   (a null pointer to data member is -1) and nothing else runs */
static bool zeros(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
    if (type.as_member_pointer())
        return false;
    auto c = type.as_class();
    if (!c)
        return true;
    if (!c->has_trivial_default_constructor() || c->has_virtual_bases())
        return false;
    for (BaseClass base : c->bases())
        if (!zeros(Type::of_class(base.base)))
            return false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member(); member && !zeros(member->type()))
            return false;
    return true;
}

bool Evaluator::static_data(Expression init, Type type, struct StaticData &made)
{
    auto layout = context.layout(type);
    if (!layout)
        return false;
    made.bytes.clear();
    made.bytes.resize(layout->size);
    memset(made.bytes.data(), 0, layout->size);
    made.addresses.clear();
    return fold_part(init, type, 0, made);
}

bool Evaluator::fold_part(Expression e, Type type, uint64_t offset,
                          struct StaticData &made)
{
    if (e.kind() == ExpressionKind::ValueInitialize)
        return zeros(e.type());
    if (auto array = type.as_array()) {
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
                  zeros(element.type())) ||
                 (element.kind() == ExpressionKind::Literal &&
                  !element.value())))
                break;
            if (!fold_part(element, array->element(), offset + i * layout->size,
                           made))
                return false;
        }
        return true;
    }
    auto c = type.as_class();
    if (!c)
        return fold_value(e, type, offset, made);
    if (e.kind() != ExpressionKind::Aggregate || c->key() == ClassKey::Union ||
        !c->bases().empty())
        return false;
    uint32_t i = 0;
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (!member || (member->bit_width() && member->name() == Name(0)))
            continue;
        if (i == e.argument_count())
            break;
        Expression element = e.argument(i++);
        uint64_t at = offset + member->offset();
        if (!member->bit_width()) {
            if (!fold_part(element, member->type(), at, made))
                return false;
            continue;
        }
        EvaluationResult bits = fold_leaf(element);
        if (bits.status != EvaluationStatus::Value)
            return false;
        for (uint32_t k = 0; k < member->bit_width(); k++) {
            uint64_t bit = member->bit_shift() + uint64_t{k};
            made.bytes[at + bit / 8] |=
                static_cast<uint8_t>((bits.value >> k & 1) << bit % 8);
        }
    }
    return true;
}

EvaluationResult Evaluator::fold_leaf(Expression e)
{
    Restore<EvaluationPurpose> as(purpose, EvaluationPurpose::StaticData);
    return evaluate_condition(e);
}

/* a scalar of at most 64 bits */
bool Evaluator::fold_value(Expression e, Type type, uint64_t offset,
                           struct StaticData &made)
{
    if (!is_scalar_value(type) || is_wide(type) || type.as_member_pointer())
        return false;
    auto size = static_cast<uint32_t>(context.layout(type)->size);
    /* an address: a pointer's, or one converted to an integer as wide */
    Expression address = e;
    while (address.kind() == ExpressionKind::Conversion &&
           (address.conversion() == ConversionKind::Integral ||
            address.conversion() == ConversionKind::PointerToIntegral ||
            address.conversion() == ConversionKind::Identity) &&
           size == 8)
        address = address.operand();
    Expression leaf = e;
    if (address.type().as_pointer())
        leaf = address;
    EvaluationResult result = fold_leaf(leaf);
    if (result.status != EvaluationStatus::Value)
        return false;
    uint64_t held = result.value;
    if (leaf.type().as_pointer() || !leaf.is_prvalue()) {
        ConstantAddress pointed = ConstantAddress::from_value(held);
        if (auto number = number_of(pointed)) {
            held = *number;
        } else if (pointed.base() == Base::Object) {
            return false;
        } else {
            made.addresses.append({.offset = static_cast<uint32_t>(offset),
                                   .at = pointed,
                                   .where = leaf.where()});
            return true;
        }
    } else if (type.representation() == FundamentalType::Float) {
        /* (a float's value is kept as the double it is) */
        held = std::bit_cast<uint32_t>(
            static_cast<float>(std::bit_cast<double>(held)));
    }
    memcpy(made.bytes.data() + offset, &held, size);
    return true;
}

} // namespace cplusplus::sema2
