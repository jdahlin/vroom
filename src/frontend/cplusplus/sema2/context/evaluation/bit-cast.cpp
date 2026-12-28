/*
 * bit-cast.cpp: [bit.cast] __builtin_bit_cast in a constant expression.
 */
module;

#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :model;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* [bit.cast]/3: "This function is constexpr if and only if To, From, and
   the types of all subobjects of To and From are types T such that": no
   union, no pointer, not volatile, and "T has no non-static data members of
   reference type." */
bool Evaluator::castable(Expression at, Type type, bool from)
{
    type = type.element_type();
    auto c = type.as_class();
    bool union_ = c && c->key() == ClassKey::Union;
    if (type.as_member_pointer()) {
        const char *note = "bit_cast to a member pointer type is not allowed "
                           "in a constant expression";
        if (from)
            note = "bit_cast from a member pointer type is not allowed in a "
                   "constant expression";
        (void)stated(at, note);
        return false;
    }
    if (type.as_pointer() || union_ || type.is_volatile()) {
        if (type.as_pointer() && from)
            (void)stated(at, "bit_cast from a pointer type is not allowed in "
                             "a constant expression");
        else if (type.as_pointer())
            (void)stated(at, "bit_cast to a pointer type is not allowed in a "
                             "constant expression");
        else if (union_ && from)
            (void)stated(at, "bit_cast from a union type is not allowed in a "
                             "constant expression");
        else if (union_)
            (void)stated(at, "bit_cast to a union type is not allowed in a "
                             "constant expression");
        else
            (void)violated(Violation::None, at);
        return false;
    }
    /* [impl.clang]: a vector of bool whose elements are not whole bytes */
    if (auto vector = type.as_vector();
        vector && vector->element().is_integral() &&
        vector->element().representation() == FundamentalType::Bool &&
        vector->lanes() % 8) {
        (void)stated(at, "bit_cast of a vector of bool whose element count is "
                         "not a multiple of the byte size is not allowed in a "
                         "constant expression");
        return false;
    }
    if (!c)
        return true;
    for (BaseClass base : c->bases())
        if (!castable(at, Type::of_class(base.base), from))
            return false;
    bool every = !c->first_unnamed_bit_field();
    /* [impl.clang] */
    if (!every)
        (void)stated(at, "constexpr bit_cast involving bit-field is not yet "
                         "supported");
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (!member || !every)
            continue;
        if (member->type().as_reference()) {
            (void)stated(at, "bit_cast of a type with a reference member is "
                             "not allowed in a constant expression");
            return false;
        }
        /* [impl.clang] */
        if (member->bit_width()) {
            (void)stated(at, "constexpr bit_cast involving bit-field is not "
                             "yet supported");
            return false;
        }
        every = castable(at, member->type(), from);
    }
    return every;
}

/* [bit.cast]: the bytes of a place that holds a value, from its offset */
static uint32_t place_size(const Context &context, const ValuePlace &place)
{
    if (place.kind == ValuePlace::Kind::BitField)
        return (place.member->bit_shift() + place.member->bit_width() + 7) / 8;
    return static_cast<uint32_t>(context.layout(place.type)->size *
                                 place.count);
}

/* [bit.cast], [basic.types]: the bits of its byte `i` that are of the value
   representation */
static uint8_t value_bits(const Context &context, const ValuePlace &place,
                          uint32_t i, bool vector)
{
    /* ([basic.fundamental]/14: a std::nullptr_t's are not) */
    if (place.type.fundamental_type() == FundamentalType::StdNullptrT)
        return 0;
    /* (x87's ten bytes of its sixteen; [impl.clang] refuses a vector's
       bit_cast of them) */
    if (!vector && place.type.is_floating_point() && !place.type.as_complex() &&
        context.float_format(place.type.representation()) ==
            common::FloatFormat::X87Extended &&
        i % 16 >= 10)
        return 0;
    if (place.kind != ValuePlace::Kind::BitField)
        return 0xff;
    uint32_t first = place.member->bit_shift();
    uint64_t bits = (uint64_t{2} << (place.member->bit_width() - 1)) - 1;
    if (i * 8 >= first)
        return static_cast<uint8_t>(bits >> (i * 8 - first));
    return static_cast<uint8_t>(bits << first >> (i * 8));
}

/* [bit.cast]/2: whether an indeterminate value may be produced of the type,
   an unsigned ordinary character type or std::byte */
static bool holds_indeterminate(Context &context, Type type)
{
    type = type.unqualified();
    if (auto enumeration = type.as_enumeration())
        return Declaration(*enumeration).name() == context.name_of("byte") &&
               enumeration->scope().owner() &&
               Declaration(*enumeration->scope().owner()).name() ==
                   context.name_of("std");
    FundamentalType which = type.representation();
    return which == FundamentalType::UnsignedChar ||
           (which == FundamentalType::Char && !context.is_signed(which));
}

/* [bit.cast]: the source of the bit_cast `e` failed: a read of an uninitialized
   object that is the source itself is the cast's failure, noted at the source
   */
bool Evaluator::no_source(Expression e)
{
    if (failure.violation == Violation::Uninitialized &&
        failure.at->where() == e.operand().where()) {
        failure.place = e.operand().where();
        failure.at = e;
    }
    return false;
}

/* [bit.cast]/2: "Each bit of the value representation of the result is
   equal to the corresponding bit in the object representation of from.
   Padding bits of the result are unspecified.  For the result and each
   object created within it, if there is no value of the object's type
   corresponding to the value representation produced, the behavior is
   undefined." */
bool Evaluator::bit_cast(ConstantAddress place, Expression e)
{
    Expression from = e.operand();
    bool vector = from.type().as_vector() || e.type().as_vector();
    if (!castable(e, from.type(), true) || !castable(e, e.type(), false))
        return false;
    Evaluated source;
    if (from.is_prvalue()) {
        source = make(from.where(), from.type());
        if (!source || !initialize(source.address(), from.type(), from))
            return no_source(e);
    } else {
        source = locate(from);
        if (!source || !ready(source.address(), from))
            return false;
        /* (a variable's kept value, in an object of its own) */
        Evaluated copied = make(from.where(), from.type());
        if (!copied ||
            !copy(copied.address(), source.address(), from.type(), from))
            return no_source(e);
        source = copied;
    }
    auto read = view(source.address());
    auto written = view(place);
    if (!read || !written)
        return static_cast<bool>(violated(Violation::OutsideLifetime, e));
    auto size = static_cast<uint32_t>(context.layout(e.type())->size);
    uint8_t *bytes = written->bytes + place.offset();
    uint8_t *mask = written->mask + place.offset();
    memset(bytes, 0, size);
    memset(mask, 0, size);
    /* the source's padding has no value whatever its mask says */
    uint32_t unions = 0;
    auto give = [&](const ValuePlace &found) {
        uint32_t end = place_size(context, found);
        for (uint32_t i = 0; i < end; i++) {
            uint8_t known = value_bits(context, found, i, vector) &
                            read->mask[found.offset + i];
            mask[found.offset + i] |= known;
            bytes[found.offset + i] |=
                static_cast<uint8_t>(read->bytes[found.offset + i] & known);
        }
        return true;
    };
    (void)each_value(context, from.type(), 0, *read, unions, false, give);
    Optional<Type> indeterminate;
    bool valid = true;
    auto check = [&](const ValuePlace &found) {
        FundamentalType which = found.type.representation();
        uint32_t end = place_size(context, found);
        /* ([basic.fundamental]/14: whatever its bytes, its value is the null
           pointer constant) */
        if (found.type.fundamental_type() == FundamentalType::StdNullptrT) {
            memset(bytes + found.offset, 0, end);
            memset(mask + found.offset, 0xff, end);
            return true;
        }
        for (uint32_t i = 0; i < end; i++) {
            uint8_t wanted = value_bits(context, found, i, vector);
            if ((mask[found.offset + i] & wanted) != wanted &&
                !holds_indeterminate(context, found.type))
                indeterminate = found.type;
            if (which == FundamentalType::Bool && wanted == 0xff &&
                bytes[found.offset + i] > 1)
                valid = false;
        }
        return !indeterminate && valid;
    };
    (void)each_value(context, e.type(), 0, *written, unions, false, check);
    if (indeterminate)
        (void)stated(e, "indeterminate value can only initialize an object of "
                        "type 'unsigned char' or 'std::byte'");
    else if (!valid)
        (void)stated(e, "a value other than 0 and 1 cannot be represented in "
                        "type 'bool'");
    return !indeterminate && valid;
}

} // namespace cplusplus::sema2

} // extern "C++"
