/*
 * object.cpp: the objects glvalues designate, their reads and their
 * modification (evaluator.h).
 */
module;

#include <algorithm>
#include <stdint.h>
#include <string.h>
#include "common/big-integer.h"

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* ---- values as bytes ---- */

static uint64_t raw_bytes(const uint8_t *from, uint32_t size)
{
    /* (of a constant size, a load each) */
    uint64_t raw = 0;
    switch (size) {
    case 1:
        return *from;
    case 4:
        memcpy(&raw, from, 4);
        return raw;
    case 8:
        memcpy(&raw, from, 8);
        return raw;
    default:
        memcpy(&raw, from, size);
        return raw;
    }
}

static uint64_t low_bits(uint32_t count)
{
    if (count >= 64)
        return UINT64_MAX;
    return (uint64_t{1} << count) - 1;
}

/* the bytes of a scalar in memory; none for one the model keeps no value
   of */
static uint32_t scalar_size(const Context &context, Type type)
{
    auto layout = context.layout(type);
    if (type.is_enumeration())
        layout = context.fundamental_layout(type.representation());
    if (!layout)
        return 0;
    return static_cast<uint32_t>(layout->size);
}

/* [basic.life] */
Optional<ConstantView> Evaluator::view(ConstantAddress at)
{
    if (at.base() == Base::Temporary)
        return memory.kept(at.number());
    if (at.base() != Base::Object)
        return none_value;
    auto place = memory.find(at.number());
    if (!place)
        return none_value;
    return memory.view(*place);
}

/* [impl.clang]: in a definition's evaluation, a parameter's object, and any of
   the function once a failure was overlooked, which may have changed it */
bool Evaluator::is_unknown(ConstantAddress object) const
{
    auto place = memory.find(object.number());
    if (!place || ConstantMemory::allocated(*place))
        return false;
    if (overlooked_count)
        return true;
    auto name = memory.named_by(*place);
    return name && context.declaration(*name).scope().kind() ==
                       ScopeKind::FunctionParameters;
}

/* [basic.life], [expr.add]: an object is there: no null pointer, no object that
   has ended, none past the end of an array */
Evaluated Evaluator::outside_lifetime(ConstantAddress at, Expression why,
                                      ObjectAccess access)
{
    (void)violated(Violation::OutsideLifetime, why);
    if (memory.deleted(at.number())) {
        failure.violation = Violation::DeletedObject;
        /* ([impl.clang]: an assignment to one is said to read it) */
        if (access == ObjectAccess::Assignment)
            access = ObjectAccess::Read;
    }
    failure.access = access;
    return {};
}

bool Evaluator::ready(ConstantAddress at, Expression why, ObjectAccess access)
{
    if (at.is_null()) {
        (void)null_read(why);
        return false;
    }
    /* ([impl.clang]: what a definition's evaluation went on after may have
       changed any object of the function) */
    if (defining && at.base() == Base::Object && is_unknown(at)) {
        (void)violated(Violation::None, why);
        return false;
    }
    if (at.is_past_end()) {
        (void)stated(why, "read of dereferenced one-past-the-end pointer is "
                          "not allowed in a constant expression");
        return false;
    }
    if (at.base() == Base::Object && (!memory.find(at.number()) || !alive(at)))
        return static_cast<bool>(outside_lifetime(at, why, access));
    return true;
}

/* [basic.life], [allocator.members]: whether the object of std::allocator's
   storage that `at` points into has begun its lifetime */
bool Evaluator::alive(ConstantAddress at)
{
    if (at.base() != Base::Object)
        return true;
    Optional<uint32_t> place = memory.find(at.number());
    if (!place)
        return true;
    if (ConstantMemory::allocated(*place) &&
        memory.allocation(*place).destroyed)
        return false;
    Optional<uint32_t> element = memory.element_of(*place, at.offset());
    return !element || memory.lifetime(*place, *element);
}

/* [class.union]: the subobject of `type` at `place` of `in` is in the active
   member of each union around it */
bool Evaluator::active(const ConstantView &in, ConstantAddress place,
                       Type type) const
{
    FoundSubobject found;
    return find_subobject(context, context.bound_type(in.type), place.offset(),
                          type, *in.active, found) &&
           ConstantAddress().through_union(found.path).union_path() ==
               place.union_path();
}

/* [class.bit]: the bits of `member` in `bytes`, which begin with its first
   one's byte: up to nine of a packed one's */
uint32_t bit_field_bytes(DataMember member)
{
    return (uint32_t{member.bit_shift()} + member.bit_width() + 7) / 8;
}

static common::UInt128 low_wide_bits(uint32_t width)
{
    return ~common::UInt128{0} >> (128 - width);
}

static common::UInt128 bit_field_bits(const uint8_t *bytes, DataMember member)
{
    common::UInt128 bits = 0;
    for (uint32_t i = 0; i < bit_field_bytes(member); i++) {
        int32_t place = static_cast<int32_t>(i * 8) - member.bit_shift();
        if (place >= 0)
            bits |= static_cast<common::UInt128>(bytes[i]) << place;
        else if (place > -8)
            bits |= static_cast<common::UInt128>(bytes[i] >> -place);
    }
    return bits & low_wide_bits(member.bit_width());
}

common::BigInteger big_field_bits(const uint8_t *bytes, DataMember member,
                                  bool is_signed)
{
    return common::BigInteger::of_bytes(bytes, bit_field_bytes(member) * 8,
                                        false)
        .shifted_right(member.bit_shift())
        .wrapped(member.bit_width(), is_signed);
}

uint8_t bit_field_mask(DataMember member, uint32_t i)
{
    uint32_t end = uint32_t{member.bit_shift()} + member.bit_width();
    uint32_t mask = 0xff;
    if (member.bit_shift() > i * 8)
        mask <<= std::min(member.bit_shift() - i * 8, 8U);
    if (end < i * 8 + 8)
        mask &= 0xffU >> (i * 8 + 8 - std::max(end, i * 8));
    return static_cast<uint8_t>(mask);
}

static bool is_whole(const uint8_t *mask, DataMember member)
{
    for (uint32_t i = 0; i < bit_field_bytes(member); i++)
        if (uint8_t own = bit_field_mask(member, i); (mask[i] & own) != own)
            return false;
    return true;
}

void set_bit_field(const Context &context, uint8_t *bytes, DataMember member,
                   ConstantValue value)
{
    FundamentalType which = member.type().representation();
    uint32_t count = bit_field_bytes(member);
    OwnedArray<uint8_t> big;
    common::UInt128 bits = value.low;
    if (is_big_integer(which)) {
        for (uint32_t i = 0; i < count; i++)
            big.append(0);
        context.big_integer_of(value, which)
            .shifted_left(member.bit_shift())
            .write(big.data(), count);
    } else if (has_two_words(which)) {
        bits = value.bits();
    }
    for (uint32_t i = 0; i < count; i++) {
        uint8_t own = bit_field_mask(member, i);
        if (!own)
            continue;
        int32_t place = static_cast<int32_t>(i * 8) - member.bit_shift();
        uint8_t given = 0;
        if (is_big_integer(which))
            given = big[i];
        else if (place >= 0)
            given = static_cast<uint8_t>(bits >> place);
        else
            given = static_cast<uint8_t>(bits << -place);
        bytes[i] = static_cast<uint8_t>((bytes[i] & ~own) | (given & own));
    }
}

/* [conv.lval] */
Evaluated Evaluator::load_bytes(Expression at, const ConstantView &from,
                                ConstantAddress place, Type type,
                                Optional<DataMember> bit_field)
{
    /* [ext:clang_atomic]: an _Atomic object is read as its T */
    type = type.atomic_value();
    uint32_t size = scalar_size(context, type);
    uint32_t offset = place.offset();
    if (!size)
        return unsupported(at, "a value of this type");
    uint32_t read = size;
    if (bit_field)
        read = bit_field_bytes(*bit_field);
    if (offset + read > from.size)
        return stated(at, "read of dereferenced one-past-the-end pointer is "
                          "not allowed in a constant expression");
    /* [class.union]/2: only the active member is within its lifetime (its
       bytes may be another's too) */
    if (from.unions && !bit_field && !active(from, place, type))
        return inactive(at, from, place);
    uint32_t kept = std::min(size, 8U);
    uint64_t raw = 0;
    uint64_t mask = 0;
    uint64_t wanted = low_bits(kept * 8);
    common::UInt128 wide = 0;
    bool defined = true;
    if (bit_field) {
        if (bit_field->bit_width() <= 128)
            wide = bit_field_bits(from.bytes + offset, *bit_field);
        raw = static_cast<uint64_t>(wide);
        defined = is_whole(from.mask + offset, *bit_field);
        wanted = 0;
    } else {
        raw = raw_bytes(from.bytes + offset, kept);
        mask = raw_bytes(from.mask + offset, kept);
    }
    if (!defined || (mask & wanted) != wanted) {
        /* [expr.const]/5.9 ([dcl.stc]/8): a mutable member of a constant
           object, which has no value kept */
        if (place.base() != Base::Variable)
            return uninitialized(at, place);
        return mutable_read(at);
    }
    if (holds_address(context, type))
        return value(memory.address_held(raw));
    FundamentalType which = type.representation();
    if (is_big_integer(which) && bit_field)
        return valued(context.kept_big_integer(
            big_field_bits(from.bytes + offset, *bit_field,
                           context.is_signed(which)),
            which));
    if (is_big_integer(which)) {
        for (uint32_t i = kept; i < size; i++)
            if (from.mask[offset + i] != 0xff)
                return uninitialized(at, place);
        return valued(context.kept_big_integer(
            common::BigInteger::of_bytes(from.bytes + offset,
                                         context.width(which),
                                         context.is_signed(which)),
            which));
    }
    if (which == FundamentalType::LongDouble ||
        which == FundamentalType::Float128)
        return valued(context.read_floating(from.bytes + offset, which));
    if (is_half_format(which))
        return value(context.half_kept(static_cast<uint16_t>(raw), which));
    if (which == FundamentalType::Float)
        return value(common::kept_of_float(static_cast<uint32_t>(raw)));
    if (which == FundamentalType::Double || which == FundamentalType::None)
        return value(raw);
    if (bit_field && size > 8) {
        unsigned unused = 128U - bit_field->bit_width();
        wide <<= unused;
        if (context.is_signed(which))
            wide = static_cast<common::UInt128>(
                static_cast<common::Int128>(wide) >> unused);
        else
            wide >>= unused;
        return valued(ConstantValue::of_bits(wide));
    }
    if (bit_field && which != FundamentalType::Bool &&
        context.is_signed(which)) {
        unsigned unused = 64U - bit_field->bit_width();
        return value(static_cast<uint64_t>(
            static_cast<int64_t>(raw << unused) >> unused));
    }
    if (size > 8)
        return valued(
            {.low = raw, .high = raw_bytes(from.bytes + offset + 8, 8)});
    return value(context.integral_value(raw, which));
}

/* where the glvalue read begins, which is where clang notes the read (a
   member's own place is its name) */
static Location first_place(Expression glvalue)
{
    while (glvalue.kind() == ExpressionKind::Member)
        glvalue = glvalue.object();
    return glvalue.where();
}

/* [dcl.init] */
Evaluated Evaluator::uninitialized(Expression at, ConstantAddress from)
{
    (void)violated(Violation::Uninitialized, at);
    if (from.base() != Base::Object)
        return {};
    if (memory.part_ended(from.number(), from.offset(), 1))
        failure.violation = Violation::OutsideLifetime;
    auto name = memory.named_by(*memory.find(from.number()));
    if (!name)
        return {};
    failure.variable = context.declaration(*name).as_variable();
    /* [basic.life]/1: read in its own initializer, `int x = x;` (a jump
       past an initialized one is ill-formed, [stmt.dcl]/3) */
    if (failure.variable && failure.variable->initializer() &&
        is_scalar_value(failure.variable->type()))
        failure.violation = Violation::OutsideLifetime;
    return {};
}

/* [class.union]: the outermost union member on the way to `place` that is not
   active, as `at` names it */
Evaluated Evaluator::inactive(Expression at, const ConstantView &in,
                              ConstantAddress place)
{
    (void)stated(at, "read of an inactive member of a union is not allowed in "
                     "a constant expression");
    uint32_t offset = place.offset();
    for (Expression e = at; e.kind() == ExpressionKind::Member;
         e = e.object()) {
        DataMember member = e.accessed_member();
        auto before = static_cast<uint32_t>(member.offset());
        if (member.type().as_reference() || before > offset)
            break;
        offset -= before;
        Type type = e.object().type();
        auto c = type.as_class();
        if (!c || c->key() != ClassKey::Union)
            continue;
        FoundSubobject found;
        if (!find_subobject(context, context.bound_type(in.type), offset, type,
                            *in.active, found))
            continue;
        uint16_t active = in.active[found.union_];
        if (active == union_position(*c, member))
            continue;
        failure.violation = Violation::InactiveMember;
        failure.member = member;
        failure.active = none_value;
        for (Declaration d : c->members())
            if (d.as_data_member() && union_position(*c, d) == active)
                failure.active = d.as_data_member();
    }
    return {};
}

/* [conv.lval]: the value of a local variable of integral type, when it has one:
   what a loop reads, without the questions a class or a pointer asks */
Evaluated Evaluator::local_value(Expression name)
{
    auto place = memory.named(name.named().index(), frame.base);
    if (!place || (defining && is_unknown(memory.address(*place))))
        return {};
    if (auto variable = name.named().as_variable();
        variable && context.has_refused_default(*variable))
        return {};
    Type type = name.type();
    ConstantView held = memory.view(*place);
    if (!type.is_integral() || type.is_volatile() || held.size > 8 ||
        context.bound_type(held.type).as_reference() ||
        raw_bytes(held.mask, held.size) != low_bits(held.size * 8))
        return {};
    return value(context.integral_value(raw_bytes(held.bytes, held.size),
                                        type.representation()));
}

/* [conv.lval]: the value of the object at `from`, read by `glvalue` */
Evaluated Evaluator::load(Expression glvalue, ConstantAddress from)
{
    Type type = glvalue.type();
    if (type.is_volatile()) {
        (void)violated(Violation::StatedOfType, glvalue);
        failure.what = "read of volatile-qualified type '{}' is not allowed "
                       "in a constant expression";
        return noted_at(first_place(glvalue));
    }
    Optional<DataMember> bit_field = designated_bit_field(glvalue);
    if (!bit_field && glvalue.kind() == ExpressionKind::Assignment &&
        designates_bit_field(glvalue))
        bit_field = chosen_field;
    Evaluated loaded = load_scalar(glvalue, from, type, bit_field);
    if (!loaded)
        return noted_at(first_place(glvalue));
    return loaded;
}

/* [conv.lval] */
Evaluated Evaluator::load_scalar(Expression glvalue, ConstantAddress from,
                                 Type type, Optional<DataMember> bit_field)
{
    if (!ready(from, glvalue))
        return {};
    switch (from.base()) {
    case Base::Object: {
        ConstantView held = memory.view(*memory.find(from.number()));
        Type root = context.bound_type(held.type);
        /* (whatever the glvalue's own type, after a const_cast) */
        if (!folding() && root.is_volatile() && root.as_class() &&
            !under_construction(from.at_offset(0, false), *root.as_class()))
            return stated(glvalue, "read of volatile object is not allowed in "
                                   "a constant expression");
        if (destroyed)
            if (Evaluated kept = kept_until_destruction(glvalue, from, type);
                !kept)
                return kept;
        return load_bytes(glvalue, held, from, type, bit_field);
    }
    case Base::Variable: {
        Variable variable =
            *context.declaration(from.declaration()).as_variable();
        /* (whatever the glvalue's own type, after a const_cast) */
        if (!folding() && variable.type().is_volatile())
            return stated(glvalue, "read of volatile object is not allowed in "
                                   "a constant expression");
        Evaluated known = variable_value(glvalue, variable);
        if (!known || (is_scalar_value(variable.type()) &&
                       !is_held_in_object(
                           variable.type().atomic_value().representation())))
            return known;
        if (reads_mutable(context, variable.type(), from.offset(), type))
            return mutable_read(glvalue);
        return load_bytes(glvalue,
                          memory.kept(static_cast<uint32_t>(known.value)), from,
                          type, bit_field);
    }
    case Base::Temporary: {
        ConstantView kept = memory.kept(from.number());
        if (!context.bound_type(kept.type).is_const())
            return stated(glvalue,
                          "read of temporary is not allowed in a constant "
                          "expression outside the expression that created "
                          "the temporary");
        if (reads_mutable(context, context.bound_type(kept.type), from.offset(),
                          type))
            return mutable_read(glvalue);
        return load_bytes(glvalue, kept, from, type, bit_field);
    }
    case Base::StringLiteral: {
        StringUnits units = context.expression(from.string()).string_units();
        uint32_t i = from.offset() / scalar_size(context, type);
        if (i >= units.count)
            return value(0);
        return value(context.integral_value(context.code_unit(units, i),
                                            type.representation()));
    }
    case Base::Null:
    case Base::Function:
    case Base::VirtualTable:
    case Base::Label:
    case Base::TypeInfo:
        break;
    }
    return violated(Violation::None, glvalue);
}

Evaluated Evaluator::kept_until_destruction(Expression at, ConstantAddress from,
                                            Type type)
{
    uint32_t place = *memory.find(from.number());
    if (from.number() == destroyed->object) {
        if (reads_mutable(context, context.bound_type(memory[place].block.type),
                          from.offset(), type))
            return mutable_read(at);
        return value(0);
    }
    if (place < destroyed->before && memory[place].extended)
        return stated(at, "read of temporary is not allowed in a constant "
                          "expression outside the expression that created the "
                          "temporary");
    return value(0);
}

/* [expr.const] */
Evaluated Evaluator::mutable_read(Expression at)
{
    if (at.kind() != ExpressionKind::Member ||
        !at.accessed_member().is_mutable())
        return stated(at, "read of mutable member is not allowed in a "
                          "constant expression");
    (void)violated(Violation::MutableMember, at);
    failure.member = at.accessed_member();
    return {};
}

/* [expr.ass]: the object at `place` may be assigned to, by `e` */
bool Evaluator::assignable(Expression e, ConstantAddress place)
{
    Expression object = e.assigned_object();
    if (!modifiable(object, place)) {
        (void)noted_at(e.where());
        return false;
    }
    if (object.type().is_volatile()) {
        (void)violated(Violation::None, object);
        return false;
    }
    /* [class.union]: through a pointer, which makes no member active */
    return object.kind() != ExpressionKind::Indirection ||
           in_active_member(object, place, ObjectAccess::Assignment);
}

/* [expr.ass]: the value `e` gives its object, its right operand's and the
   object's value until then at hand */
Evaluated Evaluator::assigned_value(Expression e, ConstantValue right,
                                    ConstantAddress place, ConstantValue before)
{
    Restore<Optional<Assignment>> active(assigning);
    assigning = Assignment{.operand = e.assigned_operand(),
                           .right = right,
                           .object = e.assigned_object(),
                           .place = place,
                           .before = before};
    return prvalue(e.assigned_value());
}

/* [expr.ass] */
bool Evaluator::store(Expression at, ConstantAddress to, Type type,
                      ConstantValue stored, Optional<DataMember> bit_field)
{
    type = type.atomic_value();
    uint32_t size = 0;
    if (type.as_reference())
        size = static_cast<uint32_t>(context.pointer_layout().size);
    else
        size = scalar_size(context, type);
    if (!size) {
        (void)unsupported(at, "a value of this type");
        return false;
    }
    auto place = view(to);
    uint32_t written = size;
    if (bit_field)
        written = bit_field_bytes(*bit_field);
    if (!place || to.offset() + written > place->size) {
        (void)violated(Violation::OutsideLifetime, at);
        return false;
    }
    uint8_t *bytes = place->bytes + to.offset();
    uint8_t *mask = place->mask + to.offset();
    if (bit_field) {
        set_bit_field(context, bytes, *bit_field, stored);
        for (uint32_t i = 0; i < written; i++)
            mask[i] |= bit_field_mask(*bit_field, i);
        return true;
    }
    if (FundamentalType which = type.representation(); is_big_integer(which)) {
        context.big_integer_of(stored, which).write(bytes, size);
        memset(mask, 0xff, size);
        return true;
    }
    if (FundamentalType which = type.representation();
        which == FundamentalType::LongDouble ||
        which == FundamentalType::Float128 || is_half_format(which)) {
        context.write_floating(stored, which, bytes);
        memset(mask, 0xff, size);
        return true;
    }
    if (type.representation() == FundamentalType::Float)
        stored.low = common::float_of_kept(stored.low);
    if (holds_address(context, type))
        stored.low = memory.held_address(stored.low);
    memcpy(bytes, &stored.low, std::min(size, 8U));
    /* (a pointer to member function's second word holds nothing here) */
    if (type.as_member_pointer())
        stored.high = 0;
    if (size > 8)
        memcpy(bytes + 8, &stored.high, 8);
    memset(mask, 0xff, size);
    return true;
}

/* ---- variables ---- */

/* `variable` is initialized where it is written: neither it nor what it is in
   was made from a template, at a point of instantiation ([temp.point]) */
static bool initialized_in_place(Variable variable)
{
    if (variable.instantiated_from() || variable.specialization())
        return false;
    for (Optional<Scope> s = variable.scope(); s; s = s->enclosing()) {
        Optional<Declaration> owner = s->owner();
        if (s->kind() == ScopeKind::FunctionParameters)
            if (auto of = s->function())
                owner = *of;
        if (!owner)
            continue;
        auto f = owner->as_function();
        auto c = owner->as_class();
        if ((f && f->explicitly() == Explicitly::Specialized) ||
            (c && c->explicitly() == Explicitly::Specialized))
            return true;
        if (owner->instantiated_from() || (f && f->specialization()) ||
            (c && c->specialization()))
            return false;
    }
    return true;
}

/* [expr.const] */
Evaluated Evaluator::variable_value(Expression name, Variable variable)
{
    bool reference = static_cast<bool>(variable.type().as_reference());
    /* (a const floating one is no constant in the language; clang folds a
       read of it all the same) */
    Type type = innermost_element(variable.type());
    bool folded = type.is_const() && !type.is_volatile() &&
                  (reads_const || ((folding() || reads_floating) &&
                                   variable.type().is_floating_point()));
    /* (a later definition may be of a constexpr one: no claim that this
       is never constant) */
    if (!reference && !folded && !variable.is_potentially_constant() &&
        !variable.is_defined() && innermost_element(variable.type()).is_const())
        return violated(Violation::UnknownInitializer, name, variable);
    if (!reference && !folded && !variable.is_potentially_constant())
        return violated(Violation::NonConstantVariable, name, variable);
    if (variable.constant_state() == ConstantState::Constant)
        return value(variable.constant_value());
    /* [basic.life]/1: read inside its own initializer, before its lifetime
       begins */
    if (variable.constant_state() == ConstantState::Evaluating)
        return violated(Violation::OutsideLifetime, name, variable);
    if (variable.constant_state() == ConstantState::NotConstant)
        return violated(Violation::InitializerNotConstant, name, variable);
    /* (none in its own initializer, `constexpr int b = b;`, nor before
       its definition: /5.8 asks an object "initialized with a constant
       expression", /4 its initializing declaration reachable; a const one
       initialized by a call is not constant-initialized, /2) */
    auto initializer = variable.initializer();
    if (!initializer && variable.instantiated_from() && !folding() &&
        context.define_initializer) {
        Checked made = (*context.define_initializer)(context, variable);
        if (!made && made.failure().why == Failure::Unsupported)
            return unsupported(name.where(), "temp.inst",
                               "an uninstantiated initializer");
        initializer = variable.initializer();
    }
    /* [temp.dep.constexpr]/2 (known once it has its initializer, which a
       specialization named in a template is given above) */
    if (variable.constant_state() == ConstantState::Dependent)
        return unsupported(name.where(), "temp.dep.constexpr",
                           "a value-dependent constant expression");
    if (!initializer) {
        /* [basic.life]/1: a defined variable whose initializer is not yet
           known is read inside it, before its lifetime begins;
           [expr.const]/5.8 asks one "whose lifetime began within the
           evaluation" or that is usable in constant expressions */
        if (reference && variable.is_defined())
            return violated(Violation::NonConstantVariable, name, variable);
        if (variable.is_defined())
            return violated(Violation::OutsideLifetime, name, variable);
        return violated(Violation::UnknownInitializer, name, variable);
    }
    /* [expr.const]/5.8: a variable "whose initialization ... is reachable":
       not one initialized after the variable that reads it is */
    const bool in_place = initialized_in_place(variable);
    if (as_of && in_place && context.is_before(*as_of, initializer->where()))
        return violated(Violation::UnknownInitializer, name, variable);
    EvaluationResult result;
    {
        Restore<Optional<Location>> then(as_of);
        if (purpose == EvaluationPurpose::Language && in_place)
            as_of = initializer->where();
        else
            as_of = none_value;
        /* (a constexpr variable has no object to read: its initializer is
           a constant expression, which lowering's fold evaluates as one) */
        Restore<EvaluationPurpose> as(purpose);
        /* (nor does static data's fold publish a number) */
        if (variable.is_constexpr() || numbers())
            purpose = EvaluationPurpose::Language;
        Restore<bool> dynamic(dynamic_initializer,
                              folded && variable.storage_duration() ==
                                            StorageDuration::Automatic);
        result = initialize_variable(variable, *initializer);
    }
    if (result.status == EvaluationStatus::Value)
        return value(result.value.low);
    /* the note is of this expression's operations, not of the variable's
       initializer */
    result.violation = Violation::InitializerNotConstant;
    result.at = name;
    result.place = none_value;
    result.variable = variable;
    trace.clear();
    failure = result;
    return {};
}

/* [expr.prim.id] */
Evaluated Evaluator::locate_name(Expression name)
{
    if (auto bound = structured_binding(name))
        return locate(*bound);
    Declaration named = name.named();
    if (auto f = named.as_function())
        return value(ConstantAddress::of_function(f->index()));
    auto variable = named.as_variable();
    if (!variable)
        return unsupported(name, "an object of this kind");
    if (context.has_refused_default(*variable))
        return violated(Violation::None, name);
    bool reference = static_cast<bool>(variable->type().as_reference());
    if (auto place = memory.named(variable->index(), frame.base)) {
        if (auto alias = memory[*place].alias)
            return value(*alias);
        if (!reference)
            return value(memory.address(*place));
        ConstantView held = memory.view(*place);
        if (held.mask[0] == 0)
            return violated(Violation::OutsideLifetime, name, *variable);
        return value(memory.address_at(held.bytes));
    }
    /* [basic.life]/6, [class.cdtor]/2: a variable in its own initializer */
    if (initializing && initializing->variable == variable->index() &&
        !reference && !initializing->object.is_null())
        return value(initializing->object);
    if (defining && variable->scope().kind() == ScopeKind::FunctionParameters) {
        if (frame.function && frame.function->parameter_scope() ==
                                  Optional<Scope>(variable->scope()))
            return violated(Violation::None, name);
        return violated(Violation::NonConstantVariable, name, *variable);
    }
    if (reference) {
        Evaluated known = variable_value(name, *variable);
        /* [expr.const]/8 (P2280R4): a reference of unknown binding refers to
           an object "whose lifetime ... includes the entire constant
           evaluation": the address of the variable stands for its, equal
           to itself alone, and nothing is read through it */
        if (!known && failure.status == EvaluationStatus::NotConstant &&
            !folding() &&
            context.has(
                LanguageFeature::UnknownReferencesInConstantExpressions) &&
            variable->constant_state() != ConstantState::Evaluating) {
            failure = {};
            return value(ConstantAddress::of_variable(variable->index()));
        }
        return known;
    }
    if (auto layout = context.layout(variable->type());
        layout && layout->size > ConstantAddress::size_limit) {
        if (layout->size > UINT32_MAX ||
            union_objects(variable->type()) != Optional<uint32_t>(0U))
            return unsupported(name, "an object of this size");
        return value(ConstantAddress::of_large_variable(variable->index()));
    }
    return value(ConstantAddress::of_variable(variable->index()));
}

/* ---- glvalues ---- */

/* the type of the whole object that `object` is in */
Optional<Type> Evaluator::whole_type(ConstantAddress object)
{
    if (auto in = view(object))
        return context.bound_type(in->type);
    if (object.base() == Base::Variable)
        return context.declaration(object.declaration()).as_variable()->type();
    return none_value;
}

/* whether `c` is `base`, or has it as a base class subobject, at `offset`
   (`whole`: of a most derived object, whose virtual bases are its) */
static bool base_at(Class c, Class base, uint64_t offset, bool whole = true)
{
    bool found = c == base && !offset;
    for (BaseClass direct : c.bases())
        if (!found && !direct.virtual_ && offset >= direct.offset)
            found = base_at(direct.base, base, offset - direct.offset, false);
    if (whole)
        for (BaseClass shared : c.virtual_bases())
            if (!found && offset >= shared.offset)
                found =
                    base_at(shared.base, base, offset - shared.offset, false);
    return found;
}

/* [conv.ptr], [class.derived] */
Evaluated Evaluator::derived_to_base(Expression at, ConstantAddress object,
                                     Type derived, Type base)
{
    if (object.is_past_end())
        return stated(at, "cannot access base class of pointer past the end "
                          "of object");
    auto from = derived.as_class();
    auto to = base.as_class();
    if (!from || !to)
        return unsupported(at, "this conversion to a base class");
    Class::BaseSubobjects found = from->find_base(*to);
    uint64_t offset = found.first_offset;
    /* [class.mi]/4: where a virtual base class is, the most derived object
       says: a variable of the class itself is one, or an array's
       element */
    if (found.virtual_base) {
        if (unknown_reference(object))
            return stated(at, "cannot find the virtual base class of an "
                              "object of unknown dynamic type");
        Optional<Class> most;
        if (auto whole = whole_type(object))
            most = innermost_element(*whole).as_class();
        uint64_t into = object.offset();
        if (most && most->size())
            into %= most->size();
        if (!most || !base_at(*most, *from, into))
            return unsupported(at, "a conversion to a virtual base class");
        for (BaseClass shared : most->virtual_bases())
            if (shared.base.index() == *found.virtual_base)
                offset += shared.offset;
        offset += object.offset() - into;
        return value(object.at_offset(static_cast<uint32_t>(offset), false));
    }
    return value(object.moved(static_cast<uint32_t>(offset)));
}

/* [expr.static.cast]/11: the object of type `derived` whose subobject
   `object` is: "Otherwise, the behavior is undefined" */
Evaluated Evaluator::base_to_derived(Expression at, ConstantAddress object,
                                     Type base, Type derived)
{
    auto from = base.as_class();
    auto to = derived.as_class();
    if (!from || !to)
        return unsupported(at, "this conversion to a derived class");
    if (object.is_past_end())
        return stated(at, "cannot access derived class of pointer past the "
                          "end of object");
    uint64_t offset = to->find_base(*from).first_offset;
    if (unknown_reference(object))
        return stated(at, "cannot cast an object of unknown dynamic type to a "
                          "derived class");
    Optional<Type> whole = whole_type(object);
    Optional<Class> c;
    /* (an array's element, a new-expression's too) */
    if (whole)
        c = innermost_element(*whole).as_class();
    if (!c || offset > object.offset())
        return unsupported(at, "this conversion to a derived class");
    /* (the object is the class's or a base of it, or a member or element
       in it is of the class) */
    auto layout = context.layout(Type::of_class(*c));
    uint64_t begin = object.offset() - offset;
    if (layout && layout->size)
        begin %= layout->size;
    if (!base_at(*c, *to, begin)) {
        FoundSubobject found;
        if (!layout || !layout->size ||
            !find_subobject(context, Type::of_class(*c),
                            static_cast<uint32_t>(begin), derived.unqualified(),
                            none_value, found))
            return stated(at, "cannot cast object to the derived class it is "
                              "no base of");
    }
    return value(object.at_offset(
        static_cast<uint32_t>(object.offset() - offset), object.is_past_end()));
}

/* [class.temporary]: an object for a prvalue, until its full-expression
   ends or as long as the reference bound to it */
Evaluated Evaluator::temporary(Expression materialize, bool extend)
{
    temporary_count++;
    if (folding())
        return violated(Violation::None, materialize);
    Expression init = materialize.operand();
    if (has_virtual_base(materialize.type()))
        return virtual_base_object(init);
    /* (of the glvalue's type: a scalar's prvalue has no cv) */
    Evaluated made = make(materialize.where(), materialize.type());
    if (!made)
        return made;
    uint32_t place = *memory.find(made.address().number());
    memory[place].temporary = true;
    memory[place].extended = extend;
    memory[place].in_written_object = extended_in == ExtendedIn::WrittenObject;
    Restore<ExtendedIn> within(extended_in);
    if (extend)
        extended_in = ExtendedIn::Temporary;
    if (!initialize(made.address(), init.type(), init, extend))
        return {};
    destroyed_later(made.address(), init.type());
    return made;
}

/* [expr.prim.lambda.capture]/12: the entity whose capture by reference
   `named` is, in the body of a lambda-expression no call of which is
   evaluated: its static_asserts and constant conditions */
static Optional<Expression> captured_by_reference(Expression named)
{
    DataMember member = named.accessed_member();
    auto closure = Declaration(member).scope().owner()->as_class()->closure();
    if (!closure || !member.type().as_reference())
        return none_value;
    for (Optional<CaptureIndex> c = closure->first_capture(); c;
         c = closure->next_capture(*c)) {
        Capture capture = closure->capture(*c);
        if (capture.kind.entity &&
            Declaration(capture.member) == Declaration(member))
            return capture.initializer;
    }
    return none_value;
}

/* [impl.clang] */
Evaluated Evaluator::share_common(Expression conditional)
{
    auto operand = conditional.common_operand();
    if (!operand)
        return value(0);
    /* (a call in it may evaluate the same expression) */
    common = none_value;
    Evaluated made = value(0);
    if (operand->is_prvalue())
        made = prvalue(*operand);
    else
        made = locate(*operand, false);
    if (!made)
        return made;
    common = Common{.operand = *operand, .made = made};
    return made;
}

/* [basic.lval]/1.1: the object or function a glvalue determines */
Evaluated Evaluator::locate(Expression glvalue, bool extend)
{
    if (common && common->operand == glvalue)
        return common->made;
    extend = extend || (extending && *extending == glvalue);
    switch (glvalue.kind()) {
    case ExpressionKind::Name:
        return locate_name(glvalue);
    case ExpressionKind::StringLiteral:
        return value(ConstantAddress::of_string(glvalue.index())
                         .through_union(++memory.strings));
    /* [expr.ref]/6.2: the member subobject */
    case ExpressionKind::Member: {
        DataMember member = glvalue.accessed_member();
        /* (P0847R7: a call's explicit object parameter is its object) */
        bool called =
            !frame.object.is_null() ||
            (frame.function && frame.function->has_explicit_object() &&
             frame.function->member_of() ==
                 Declaration(member).scope().owner()->as_class());
        if (!called)
            if (auto entity = captured_by_reference(glvalue))
                return locate(*entity, extend);
        /* ([class.temporary]/6.4: of non-reference type) */
        Evaluated object =
            locate(glvalue.object(), extend && !member.type().as_reference());
        if (!object)
            return object;
        ConstantAddress at = object.address();
        /* [impl.clang] offsetof's idiom: a member of a number */
        if (numbers() && number_of(at) && !member.bit_width() &&
            !member.type().as_reference())
            return value(number_address(*number_of(at) + member.offset()));
        if (at.is_null() || at.is_past_end())
            return stated(glvalue, "cannot access field of null pointer or "
                                   "of one past the end of an object");
        at = member_place(at, member);
        auto reference = member.type().as_reference();
        if (!reference)
            return value(at);
        /* /6.2: "If E2 is declared to have type 'reference to T', then
           E1.E2 is an lvalue": the object it refers to */
        Type held = context.pointer_to(reference->referred());
        if (at.base() == Base::Variable) {
            Variable variable =
                *context.declaration(at.declaration()).as_variable();
            Evaluated known = variable_value(glvalue, variable);
            if (!known)
                return known;
            return load_bytes(glvalue,
                              memory.kept(static_cast<uint32_t>(known.value)),
                              at, held, none_value);
        }
        if (!ready(at, glvalue) ||
            !in_active_member(glvalue.object(), object.address(),
                              ObjectAccess::Read))
            return {};
        auto in = view(at);
        if (!in)
            return violated(Violation::None, glvalue);
        if (at.base() == Base::Temporary &&
            !context.bound_type(in->type).is_const())
            return stated(glvalue,
                          "read of temporary is not allowed in a constant "
                          "expression outside the expression that created "
                          "the temporary");
        ConstantView whole = *in;
        /* (found by its own type, not the pointer's) */
        whole.unions = 0;
        return load_bytes(glvalue, whole, at, held, none_value);
    }
    case ExpressionKind::VectorElement:
        return locate_lane(glvalue, extend);
    /* [ext:gnu_complex]: the part __real__ or __imag__ names */
    case ExpressionKind::Unary: {
        auto complex = glvalue.operand().type().as_complex();
        if (!complex && glvalue.unary_operator() == UnaryOperator::Real)
            return locate(glvalue.operand(), extend);
        if (!complex)
            break;
        Evaluated whole = locate(glvalue.operand(), extend);
        if (!whole)
            return whole;
        uint32_t i = 0;
        if (glvalue.unary_operator() == UnaryOperator::Imag)
            i = 1;
        return value(
            part_at(whole.address(), complex->part().unqualified(), i));
    }
    case ExpressionKind::MemberPointerAccess:
        return locate_through_pointer(glvalue, extend);
    case ExpressionKind::Indirection: {
        /* ([class.temporary]/6.3: the element of an array a reference
           extends) */
        Restore<Optional<Expression>> restore(extending, extending);
        if (extend)
            extending = glvalue.subscripted_array();
        Evaluated pointer = prvalue(glvalue.operand());
        /* ([impl.clang]: p[0] is not said to be one) */
        if (pointer && !pointer.value && !numbers() && !glvalue.is_subscript())
            return stated(glvalue, "dereferencing a null pointer is not "
                                   "allowed in a constant expression");
        return pointer;
    }
    case ExpressionKind::Materialize:
        return temporary(glvalue, extend);
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        return call(glvalue);
    case ExpressionKind::Constant:
        return value(glvalue.constant().low);
    case ExpressionKind::Conversion:
        if (glvalue.conversion() == ConversionKind::Qualification ||
            glvalue.conversion() == ConversionKind::Identity)
            return locate(glvalue.operand(), extend && !glvalue.is_moved());
        if (glvalue.conversion() == ConversionKind::DerivedToBase) {
            Evaluated object = locate(glvalue.operand(), extend);
            if (!object)
                return object;
            return derived_to_base(glvalue, object.address(),
                                   glvalue.operand().type(), glvalue.type());
        }
        if (glvalue.conversion() == ConversionKind::BaseToDerived) {
            Evaluated object = locate(glvalue.operand(), extend);
            if (!object)
                return object;
            return base_to_derived(glvalue, object.address(),
                                   glvalue.operand().type(), glvalue.type());
        }
        /* /5.15: a reinterpret_cast of a glvalue */
        if (glvalue.conversion() == ConversionKind::Pointer) {
            if (!casts_addresses())
                return violated(Violation::ReinterpretCast, glvalue);
            return locate(glvalue.operand(), extend);
        }
        break;
    case ExpressionKind::DynamicCast:
        return cast_dynamically(glvalue);
    case ExpressionKind::Assignment: {
        ConstantValue before;
        return assign(glvalue, before);
    }
    case ExpressionKind::ArrayElement: {
        /* (the element's initializer asked for alone, by the lowering: which
           element, its loop says at run time) */
        if (glvalue.element_loop() >= element_indexes.size())
            return violated(Violation::None, glvalue);
        Evaluated array = locate(glvalue.operand(), extend);
        auto layout = context.layout(glvalue.type());
        if (!array || !layout)
            return array;
        uint32_t index = element_indexes[element_indexes.size() - 1 -
                                         glvalue.element_loop()];
        return value(
            array.address().moved(index * static_cast<uint32_t>(layout->size)));
    }
    case ExpressionKind::Comma:
        if (Evaluated left = discard(glvalue.left()); !left && !overlooked())
            return left;
        return locate(glvalue.right(), extend);
    case ExpressionKind::Conditional: {
        Restore<Optional<Common>> restore(common, common);
        if (Evaluated shared = share_common(glvalue); !shared)
            return shared;
        Evaluated condition = prvalue(glvalue.condition());
        if (!condition)
            return condition;
        /* [impl.clang]: `__builtin_constant_p(e) ? e : other` folds e as the
           probe did */
        Expression chooses = glvalue.condition().without_conversions();
        Restore<bool> reads(
            reads_floating,
            reads_floating || chooses.kind() == ExpressionKind::ConstantProbe);
        if (condition.value)
            return locate(glvalue.if_true(), extend);
        return locate(glvalue.if_false(), extend);
    }
    case ExpressionKind::TypeId:
        return locate_type_info(glvalue);
    /* [declval]: a type trait's operand is no object */
    case ExpressionKind::Assigned:
    /* [except.throw]/3: the exception object's, known when it is thrown */
    case ExpressionKind::Caught:
        return violated(Violation::None, glvalue);
    default:
        break;
    }
    return unsupported(glvalue, "an object of this kind");
}

/* [expr.typeid]/2-4: the std::type_info object of the type a typeid names, or
   of the dynamic type of its polymorphic glvalue (a constant in C++20) */
Evaluated Evaluator::locate_type_info(Expression e)
{
    Type identified = e.identified_type();
    if (identified.is_dependent())
        return unsupported(e.where(), "temp.dep.constexpr",
                           "a value-dependent constant expression");
    if (e.identifies_dynamic_type()) {
        if (folding())
            return violated(Violation::None, e);
        Evaluated object = locate(*e.identified_object());
        if (!object)
            return object;
        if (object.address().is_null())
            return stated(e, "dereferenced null pointer is not allowed in a "
                             "constant expression");
        /* (a variable itself, whatever is known of its value) */
        if (ConstantAddress at = object.address();
            at.base() == Base::Variable && !at.offset()) {
            Type of =
                context.declaration(at.declaration()).as_variable()->type();
            auto c = of.as_class();
            if (c && *c == *e.identified_object()->type().as_class())
                return value(ConstantAddress::of_type_info(
                    memory.type_info_number(Type::of_class(*c).stored())));
        }
        Optional<DynamicType> dynamic = dynamic_type(e, object.address());
        if (!dynamic)
            return {};
        identified = Type::of_class(dynamic->of);
    }
    return value(ConstantAddress::of_type_info(
        memory.type_info_number(identified.stored())));
}

/* [expr.mptr.oper]/2: the member the pointer designates, of the object */
Evaluated Evaluator::locate_through_pointer(Expression access, bool extend)
{
    Evaluated object = locate(access.left(), extend);
    if (!object)
        return object;
    Evaluated pointer = prvalue(access.right());
    if (!pointer)
        return pointer;
    /* /6: "If the second operand is the null member pointer value, the
       behavior is undefined." */
    if (!pointer.value)
        return stated(access, "a null member pointer is applied to an object");
    DataMember member =
        *context.member_of_value(pointer.value).as_data_member();
    Class of = *member.scope().owner()->as_class();
    object = related_object(access, object.address(), pointer.value,
                            of.enclosing_named());
    if (!object)
        return object;
    ConstantAddress named =
        object.address().moved(static_cast<uint32_t>(of.offset_in_named()));
    return value(member_place(named, member));
}

/* whether one subobject of `owner` is in `of`, or of `of` in `owner`, so that
   a member of `owner` is found through `of` without the path to it (a pointer
   to member's value is the member alone) */
static bool reaches_one(Class of, Class owner)
{
    if (Declaration(of) == Declaration(owner))
        return true;
    Class::BaseSubobjects up = of.find_base(owner);
    if (up.count)
        return up.count == 1 && !up.virtual_base;
    Class::BaseSubobjects down = owner.find_base(of);
    return down.count == 1 && !down.virtual_base;
}

/* [expr.mptr.oper]/4: the subobject of class `owner`, whose member a pointer
   to member designates, of the object at `object`, the left operand of
   `access`: a base of it, or, where "the dynamic type of E1 ... contains the
   member", a class derived from it */
Evaluated Evaluator::related_object(Expression access, ConstantAddress object,
                                    uint64_t pointer, Class owner)
{
    if (object.is_null() || object.is_past_end())
        return stated(access, "cannot access field of null pointer or of one "
                              "past the end of an object");
    Type left = access.left().type();
    auto c = left.as_class();
    if (auto offset = Context::member_offset_of_value(pointer)) {
        /* (the left operand's class is the pointer's, or derived from it) */
        Class of =
            *access.right().type().as_member_pointer()->class_type().as_class();
        if (*c != of) {
            Evaluated base =
                derived_to_base(access, object, left, Type::of_class(of));
            if (!base)
                return base;
            object = base.address();
        }
        return value(object.moved(static_cast<uint32_t>(*offset)));
    }
    if (c && Declaration(*c) == Declaration(owner))
        return value(object);
    if (!c || !reaches_one(*c, owner))
        return unsupported(access, "a member of this class");
    if (c->derives_from(owner))
        return derived_to_base(access, object, Type::of_class(*c),
                               Type::of_class(owner));
    return base_to_derived(access, object, Type::of_class(*c),
                           Type::of_class(owner));
}

/* where `owner` is in `of`, or less where `of` is in `owner`; the first of
   more */
static int64_t offset_between(Class of, Class owner)
{
    if (auto up = of.find_base(owner); up.count)
        return static_cast<int64_t>(up.first_offset);
    return -static_cast<int64_t>(owner.find_base(of).first_offset);
}

/* [conv.mem]/2, [expr.static.cast]/12: the pointer to member value converted
   to the type of `e`, another class's, which the member it designates has to
   be reached through */
Evaluated Evaluator::converted_member(Expression e, uint64_t pointer)
{
    if (!pointer)
        return value(pointer);
    Declaration member = context.member_of_value(pointer);
    Class owner = member.scope().owner()->as_class()->enclosing_named();
    auto to = e.type().as_member_pointer()->class_type().as_class();
    auto from = e.operand().type().as_member_pointer()->class_type().as_class();
    auto offset = Context::member_offset_of_value(pointer);
    if (to && !offset && reaches_one(*to, owner))
        return value(pointer);
    /* (which of more: known of the class converted from) */
    if (to && from && (*to == *from || reaches_one(*to, *from)) &&
        (offset || reaches_one(*from, owner))) {
        int64_t there = offset.value_or(offset_between(*from, owner)) +
                        offset_between(*to, *from);
        if (there >= 0 && *to != owner && to->find_base(owner).count > 1)
            return value(MemberPointerValue::through(pointer, there));
        if (reaches_one(*to, owner) && offset_between(*to, owner) == there)
            return value(static_cast<uint32_t>(pointer));
        return stated(e, "the class of this pointer to member neither contains "
                         "the original member nor is a base or derived class "
                         "of the class containing it");
    }
    /* [conv.mem]/2 (CWG170): of neither a base of the class nor a class
       derived from it */
    if (to && !to->find_base(owner).count && !owner.find_base(*to).count)
        return stated(e, "the class of this pointer to member neither contains "
                         "the original member nor is a base or derived class "
                         "of the class containing it");
    return unsupported(e.where(), "expr.const",
                       "a pointer to a member of this class");
}

/* [expr.ref] */
ConstantAddress Evaluator::member_place(ConstantAddress object,
                                        DataMember member) const
{
    ConstantAddress place =
        object.moved(static_cast<uint32_t>(member.offset()));
    auto c = member.scope().owner()->as_class();
    if (c && c->key() == ClassKey::Union)
        place = place.through_union(union_position(*c, member));
    return place;
}

/* whether a class has a trivial default constructor that is not deleted */
static bool default_creates(Class c)
{
    auto constructor = c.default_constructor();
    return c.has_trivial_default() &&
           (!constructor || !constructor->is_deleted());
}

/* [class.union]/6: `member` of the union assigned through `at`, of which an
   object is made when it is not active */
bool Evaluator::makes_active(ConstantAddress union_, Class c, DataMember member,
                             Expression at)
{
    auto now = active_member(union_, c);
    if (!now || **now == union_position(c, member))
        return true;
    if (defining && is_unknown(union_))
        return static_cast<bool>(violated(Violation::None, at));
    /* "... has class type and a non-trivial or deleted default constructor":
       none is made */
    auto of = innermost_element(member.type()).as_class();
    if (of && !default_creates(*of)) {
        (void)inactive(at, *view(union_), member_place(union_, member));
        failure.access = ObjectAccess::Assignment;
        return false;
    }
    for (ConstantAddress filled : filling)
        if (filled.same_place(union_))
            return static_cast<bool>(stated_in_call(
                at, "assignment would change active union member "
                    "during the initialization of a different "
                    "member"));
    activate(union_, c, member);
    return true;
}

/* [class.union]/6: "In an assignment expression of the form E1 = E2 that
   uses either the built-in assignment operator or a trivial assignment
   operator, for each element X of S(E1), if modification of X would have
   undefined behavior under [basic.life], an object of the type of X is
   implicitly created in the nominated storage" */
Evaluated Evaluator::locate_assigned(Expression glvalue)
{
    if (glvalue.kind() == ExpressionKind::Member &&
        !glvalue.accessed_member().type().as_reference()) {
        Evaluated object = locate_assigned(glvalue.object());
        if (!object)
            return object;
        if (object.address().is_null() || object.address().is_past_end())
            return locate(glvalue);
        auto c = glvalue.object().type().as_class();
        if (c && c->key() == ClassKey::Union) {
            ConstantAddress there =
                member_place(object.address(), glvalue.accessed_member());
            DataMember member = glvalue.accessed_member();
            Type type = member.type();
            if (context.layout(type) &&
                there.base() == ConstantAddress::Base::Object)
                memory.restart_part(there.number(), there.offset(),
                                    own_size(context, type), class_index(type));
            if (!modifiable(glvalue, object.address(),
                            own_size(context, Type::of_class(*c))) ||
                !makes_active(object.address(), *c, member, glvalue))
                return {};
        }
        return value(member_place(object.address(), glvalue.accessed_member()));
    }
    /* (a[b] of an array: *(a + b)) */
    if (glvalue.kind() == ExpressionKind::Indirection &&
        glvalue.operand().kind() == ExpressionKind::Binary) {
        Expression sum = glvalue.operand();
        Expression array = sum.left();
        if (sum.binary_operator() == BinaryOperator::Add &&
            array.kind() == ExpressionKind::Conversion &&
            array.conversion() == ConversionKind::ArrayToPointer) {
            Evaluated first = locate_assigned(array.operand());
            if (!first)
                return first;
            Evaluated index = prvalue(sum.right());
            if (!index)
                return index;
            return pointer_binary(sum, first.value, index.value);
        }
    }
    return locate(glvalue);
}

/* ---- modification ---- */

/* [expr.const]/5.16: a modification is "applied to a non-volatile lvalue
   of literal type that refers to a non-volatile object whose lifetime
   began within the evaluation of E" */
bool Evaluator::under_construction(ConstantAddress at, Class c) const
{
    bool found = false;
    for (const UnderConstruction &active : constructing)
        found = found || (active.object.same_place(at) && active.of == c);
    return found;
}

/* [dcl.type.cv]/4: whether a subobject of the `root` that `at` points into,
   which `at` is or is in, is const (`root` itself aside).  [class.ctor]/5: const semantics "are not applied
   on an object under construction", whatever const object it is part of; nor
   to a mutable member.  `made`: what is modified, or made, there */
bool Evaluator::in_const_part(ConstantAddress at, Type root, Type made) const
{
    uint32_t left = at.offset();
    Type type = root;
    bool constant = false;
    for (bool whole = true;; whole = false) {
        /* ([basic.type.qualifier]/3: an array is as const as its elements) */
        while (auto array = type.as_array()) {
            whole = false;
            type = array->element();
            auto layout = context.layout(type);
            if (!layout || !layout->size)
                return constant;
            left %= static_cast<uint32_t>(layout->size);
        }
        auto c = type.as_class();
        if (c &&
            under_construction(at.at_offset(at.offset() - left, false), *c))
            constant = false;
        else if (!whole && type.is_const())
            constant = true;
        if (!c || c->key() == ClassKey::Union ||
            (!left && context.unqualified(type) == context.unqualified(made)))
            return constant;
        Optional<Type> inner;
        bool changes = false;
        uint32_t begins = 0;
        for (BaseClass base : c->bases()) {
            auto layout = context.layout(Type::of_class(base.base));
            if (!base.base.is_empty() && layout && base.offset <= left &&
                left < base.offset + layout->size) {
                inner = Type::of_class(base.base);
                begins = static_cast<uint32_t>(base.offset);
            }
        }
        for (Declaration d : c->members()) {
            auto member = d.as_data_member();
            if (!member || member->bit_width())
                continue;
            auto layout = context.layout(member->type());
            if (layout && member->offset() <= left &&
                left < member->offset() + layout->size) {
                inner = member->type();
                begins = static_cast<uint32_t>(member->offset());
                changes = member->is_mutable();
            }
        }
        if (!inner)
            return constant;
        constant = constant && !changes;
        type = *inner;
        left -= begins;
    }
}

bool Evaluator::modifiable(Expression at, ConstantAddress to, uint32_t size)
{
    if (to.is_null()) {
        (void)stated(at, "assignment to dereferenced null pointer is not "
                         "allowed in a constant expression");
        return false;
    }
    if (to.is_past_end()) {
        (void)stated(at, "assignment to dereferenced one-past-the-end "
                         "pointer is not allowed in a constant expression");
        return false;
    }
    if (to.base() != Base::Object) {
        (void)violated(Violation::Modification, at);
        return false;
    }
    auto place = memory.find(to.number());
    if (!place)
        return static_cast<bool>(
            outside_lifetime(to, at, ObjectAccess::Assignment));
    if (*place < probe_floor) {
        (void)violated(Violation::Modification, at);
        return false;
    }
    if (destroyed && to.number() == destroyed->object &&
        reads_mutable(context, context.bound_type(memory[*place].block.type),
                      to.offset(), at.type()))
        return static_cast<bool>(
            stated(at, "assignment to mutable member is not allowed in a "
                       "constant expression"));
    if (destroyed && *place < destroyed->before && memory[*place].extended)
        return static_cast<bool>(
            stated(at, "assignment to temporary is not allowed in a constant "
                       "expression outside the expression that created the "
                       "temporary"));
    Type target = at.type();
    if (at.kind() == ExpressionKind::New)
        target = target.as_pointer()->pointee();
    if (at.kind() == ExpressionKind::Destroy)
        target = at.destroyed_type();
    bool ended = memory.part_ended(to.number(), to.offset(), size);
    /* (a union whose active member was destroyed is there still) */
    if (auto c = target.as_class(); c && c->key() == ClassKey::Union &&
                                    at.kind() == ExpressionKind::Destroy)
        ended =
            memory.union_ended(to.number(), to.offset(),
                               own_size(context, target), class_index(target));
    if (!alive(to) || ended)
        return static_cast<bool>(
            outside_lifetime(to, at, ObjectAccess::Assignment));
    if (memory[*place].read_only) {
        /* (a mutable member of a const object may be modified,
           [dcl.type.cv]/4) */
        if (at.kind() == ExpressionKind::Member &&
            at.accessed_member().is_mutable())
            return true;
        if (reads_mutable(context,
                          context.bound_type(memory[*place].block.type),
                          to.offset(), target))
            return true;
        (void)violated(Violation::StatedOfType, at);
        failure.what = "modification of object of const-qualified type '{}' "
                       "is not allowed in a constant expression";
        return false;
    }
    if (in_const_part(to, context.bound_type(memory[*place].block.type),
                      target))
        return static_cast<bool>(
            stated(at, "modification of object of const-qualified type is not "
                       "allowed in a constant expression"));
    return true;
}

/* [expr.cond]/5: the object the chosen operand of a conditional of
   bit-fields designates, through a comma or an assignment */
Evaluated Evaluator::locate_field(Expression glvalue, bool reads,
                                  Optional<DataMember> &field)
{
    if (glvalue.kind() == ExpressionKind::Conditional) {
        Restore<Optional<Common>> restore(common, common);
        if (Evaluated shared = share_common(glvalue); !shared)
            return shared;
        Evaluated condition = prvalue(glvalue.condition());
        if (!condition)
            return condition;
        Expression chosen = glvalue.if_false();
        if (condition.value)
            chosen = glvalue.if_true();
        if (chosen.kind() == ExpressionKind::Throw)
            return discard(chosen);
        return locate_field(chosen, reads, field);
    }
    if (glvalue.kind() == ExpressionKind::Comma) {
        if (Evaluated left = discard(glvalue.left()); !left && !overlooked())
            return left;
        return locate_field(glvalue.right(), reads, field);
    }
    chosen_field = none_value;
    Evaluated place;
    if (reads || glvalue.kind() == ExpressionKind::Assignment)
        place = locate(glvalue);
    else
        place = locate_assigned(glvalue);
    field = designated_bit_field(glvalue);
    if (!field)
        field = chosen_field;
    return place;
}

/* [expr.ass]/1: "The right operand is sequenced before the left operand";
   /6: E1 of E1 op= E2 evaluated once */
Evaluated Evaluator::assign(Expression e, ConstantValue &before)
{
    if (folding())
        return violated(Violation::None, e);
    Expression object = e.assigned_object();
    /* [impl.clang]: an _Atomic object is initialized and read in a constant
       expression, and not written */
    if (object.type().as_atomic())
        return violated(Violation::None, e);
    if (auto c = object.type().as_class())
        return assign_class(e, *c);
    if (object.type().as_complex() && e.compound_operator()) {
        /* [impl.clang]: no compound assignment of a complex value is a
           constant expression; ++ and -- are (their one is written where
           the operator is) */
        Expression one = e.assigned_operand();
        if (one.kind() != ExpressionKind::Literal || one.where() != e.where())
            return violated(Violation::None, e);
    }
    if (object.type().as_vector() || object.type().as_complex())
        return assign_vector(e);
    Expression operand = e.assigned_operand();
    Evaluated right = prvalue(operand);
    if (!right)
        return right;
    bool reads = static_cast<bool>(e.compound_operator());
    /* (which of two fields is known when it runs) */
    bool either = designates_bit_field(object) && !designated_bit_field(object);
    Optional<DataMember> bit_field;
    Evaluated place;
    if (either)
        place = locate_field(object, reads, bit_field);
    else if (reads)
        place = locate(object);
    else
        place = locate_assigned(object);
    if (!place)
        return place;
    if (!assignable(e, place.address()))
        return {};
    if (!either)
        bit_field = designated_bit_field(object);
    Evaluated old = value(0);
    if (reads && either)
        old = load_scalar(object, place.address(), object.type(), bit_field);
    else if (reads)
        old = load(object, place.address());
    if (!old)
        return noted_at(e.where());
    Evaluated assigned =
        assigned_value(e, right.constant(), place.address(), old.constant());
    if (!assigned)
        return assigned;
    if (!store(object, place.address(), object.type(), assigned.constant(),
               bit_field))
        return {};
    before = old.constant();
    if (either)
        chosen_field = bit_field;
    return place;
}

/* clang's words for an access through no name of the member */
static const char *outside_union_member(ObjectAccess access)
{
    switch (access) {
    case ObjectAccess::Read:
        break;
    case ObjectAccess::Assignment:
        return "assignment to an inactive member of a union is not allowed in "
               "a constant expression";
    case ObjectAccess::MemberCall:
        return "member call on an inactive member of a union is not allowed "
               "in a constant expression";
    case ObjectAccess::Destruction:
        return "destruction of an inactive member of a union is not allowed "
               "in a constant expression";
    }
    return "read of an inactive member of a union is not allowed in a "
           "constant expression";
}

/* whether the object `glvalue` designates, at `at`, is in no variant member
   that is not active */
bool Evaluator::in_active_member(Expression glvalue, ConstantAddress at,
                                 ObjectAccess access)
{
    auto in = view(at);
    if (at.base() == Base::Variable)
        if (auto of = context.declaration(at.declaration()).as_variable();
            of->is_constexpr() &&
            of->constant_state() == ConstantState::Constant &&
            !is_scalar_value(of->type()))
            in = memory.kept(static_cast<uint32_t>(of->constant_value()));
    /* (which member of an object not known is active is not either) */
    if (!in || !in->unions ||
        (defining && at.base() == Base::Object && is_unknown(at)) ||
        active(*in, at, glvalue.type()))
        return true;
    (void)inactive(glvalue, *in, at);
    failure.access = access;
    if (failure.violation == Violation::Stated)
        failure.what = outside_union_member(access);
    return false;
}

/* [class.copy.assign]/12: a trivial copy assignment */
Evaluated Evaluator::assign_class(Expression e, Class)
{
    Expression operand = e.assigned_operand();
    Expression assigned = e.assigned_object();
    Evaluated source;
    if (operand.is_prvalue() &&
        operand.kind() == ExpressionKind::LvalueToRvalue)
        source = locate(operand.operand());
    else if (operand.is_prvalue())
        source = discard(operand);
    else
        source = locate(operand);
    if (!source)
        return source;
    /* [class.union]/6: an assignment expression alone creates a variant
       member */
    Evaluated object;
    if (e.is_assigning_call())
        object = locate(assigned);
    else
        object = locate_assigned(assigned);
    if (!object) {
        /* (clang's word for a class's assignment operator) */
        if (failure.violation == Violation::InactiveMember)
            failure.access = ObjectAccess::MemberCall;
        return object;
    }
    if ((e.is_assigning_call() ||
         assigned.kind() == ExpressionKind::Indirection) &&
        !in_active_member(assigned, object.address(), ObjectAccess::MemberCall))
        return {};
    if (!modifiable(assigned, object.address()))
        return noted_at(e.where());
    if (!object.address().same_place(source.address()) &&
        !copy(object.address(), source.address(), assigned.type(), e))
        return {};
    return object;
}

/* ---- constant values ---- */

/* [expr.const]/11: "a pointer to an object with static storage duration,
   the address past the end of such an object, the address of a
   non-immediate function, or a null pointer value"; the object being
   evaluated, `object`, is the variable `self` afterwards, and a temporary
   it extends is kept */
Evaluated Evaluator::constant_address(uint64_t bits, Expression at,
                                      Optional<DeclarationIndex> self,
                                      ConstantAddress object, bool reference)
{
    ConstantAddress a = ConstantAddress::from_value(bits);
    const char *temporary = "pointer to temporary is not a constant expression";
    if (reference)
        temporary = "reference to temporary is not a constant expression";
    switch (a.base()) {
    case Base::Null:
    case Base::StringLiteral:
    case Base::Temporary:
    case Base::VirtualTable:
    case Base::Label:
    case Base::TypeInfo:
        return value(a);
    case Base::Object: {
        /* (each thread has its own: [expr.const]/11 "an object with static
           storage duration", and so of what a thread_local variable
           extends) */
        Optional<Variable> own;
        if (initializing)
            own = context.declaration(initializing->variable).as_variable();
        bool per_thread =
            own && (own->is_thread_local() ||
                    own->storage_duration() != StorageDuration::Static);
        if (per_thread && a.same_object(object))
            return violated(Violation::PointerToVariable, at, *own);
        if (self && a.same_object(object))
            return value(a.in(ConstantAddress::of_variable(*self)));
        auto place = memory.find(a.number());
        if (!place)
            return violated(Violation::OutsideLifetime, at);
        if (!memory[*place].extended || per_thread)
            return stated(at, temporary);
        /* [impl.clang] (not [class.temporary]/6, CWG1697): nor is one that a
           reference in the T{...} a variable is initialized by is bound to;
           a variable that need not be constant is given it all the same, as
           code gives the temporary the variable's lifetime */
        if (memory[*place].in_written_object && own &&
            (own->is_constexpr() || own->is_constinit()))
            return stated(at, temporary);
        Type type = context.bound_type(memory[*place].block.type);
        /* [impl.clang] ([expr.const]/2 has no such rule before CWG2828): a
           temporary with a destructor to run is no constant */
        if (auto c = type.as_class(); c && c->has_nontrivial_destructor())
            return stated(at, temporary);
        Evaluated kept =
            kept_value(ConstantAddress::of_object(a.number()), type, at, self);
        if (!kept)
            return kept;
        return value(a.in(
            ConstantAddress::of_temporary(static_cast<uint32_t>(kept.value))));
    }
    case Base::Variable: {
        Variable variable = *context.declaration(a.declaration()).as_variable();
        /* [expr.const]/11: "the address of an object with static storage
           duration" */
        if (variable.type().as_reference() ||
            variable.storage_duration() != StorageDuration::Static ||
            variable.is_thread_local() ||
            variable.scope().kind() == ScopeKind::FunctionParameters)
            return violated(Violation::PointerToVariable, at, variable);
        /* [impl.clang]: the loader knows where an imported one is (a
           template argument only names it) */
        if (in_initializer && context.is_imported(variable))
            return violated(Violation::PointerToVariable, at, variable);
        return value(a);
    }
    case Base::Function: {
        Function f = *context.declaration(a.declaration()).as_function();
        if (f.constexpr_kind() == ConstexprKind::Consteval)
            return stated(at, "pointer to a consteval declaration is not a "
                              "constant expression");
        if (in_initializer && context.is_imported(f))
            return stated(at, "the address of an imported function is not a "
                              "constant expression");
        return value(a);
    }
    }
    return {};
}

/* [expr.const]/11: nor is "a pointer-to-member value ... that designates an
   immediate function" one */
Evaluated Evaluator::constant_member(uint64_t bits, Expression at)
{
    if (!bits)
        return value(bits);
    auto f = context.member_of_value(bits).as_function();
    if (f && f->constexpr_kind() == ConstexprKind::Consteval)
        return stated(at, "pointer to a consteval declaration is not a "
                          "constant expression");
    /* (a virtual one's is a thunk of this unit's) */
    if (f && in_initializer && !f->is_virtual() && context.is_imported(*f))
        return stated(at, "the address of an imported function is not a "
                          "constant expression");
    return value(bits);
}

/* whether the value there is whole */
static bool holds_value(const Context &context, const ConstantView &from,
                        const ValuePlace &found)
{
    auto size = static_cast<uint32_t>(context.pointer_layout().size);
    if (found.kind != ValuePlace::Kind::Reference &&
        found.kind != ValuePlace::Kind::VirtualTablePointer)
        size = static_cast<uint32_t>(context.layout(found.type)->size *
                                     found.count);
    const uint8_t *mask = from.mask + found.offset;
    if (found.member)
        return is_whole(mask, *found.member);
    bool whole = true;
    for (uint32_t i = 0; i < size; i++)
        whole = whole && mask[i] == 0xff;
    return whole;
}

/* [class.copy.ctor]/14: a class's trivial copy reads each of its members'
   values (a union's, its object representation) */
bool Evaluator::fully_initialized(ConstantAddress place, Class c, Expression at)
{
    auto from = view(place);
    if (!from || c.key() == ClassKey::Union)
        return true;
    bool whole = true;
    auto visit = [&](const ValuePlace &found) {
        whole = holds_value(context, *from, found);
        return whole;
    };
    FoundSubobject found;
    if (from->unions &&
        !find_subobject(context, context.bound_type(from->type), place.offset(),
                        Type::of_class(c), none_value, found))
        return true;
    uint32_t unions = found.union_;
    (void)each_value(context, Type::of_class(c), place.offset(), *from, unions,
                     false, visit);
    return whole || static_cast<bool>(
                        stated_in_call(at, "subobject is not initialized"));
}

/* the object at `place` kept, once each of its values is a constant
   ([expr.const]/11); its kept block's number */
Evaluated Evaluator::kept_value(ConstantAddress place, Type type, Expression at,
                                Optional<DeclarationIndex> self)
{
    uint32_t object = *memory.find(place.number());
    if (memory[object].kept)
        return value(memory[object].kept - 1);
    uint32_t block = memory.keep(object);
    if (initializing)
        memory.own(block, initializing->variable);
    /* (the walk reads the stack's copy, which nothing here moves) */
    ConstantView from = memory.view(object);
    auto bytes = static_cast<uint32_t>(context.pointer_layout().size);
    /* (a pointer to data member narrower than its value is held as an
       address is) */
    auto member_held = [&](uint64_t held, Type of) {
        if (holds_address(context, of))
            return memory.address_held(held);
        return held;
    };
    auto visit = [&](const ValuePlace &found) {
        uint32_t size = bytes;
        if (found.kind != ValuePlace::Kind::Reference &&
            found.kind != ValuePlace::Kind::VirtualTablePointer)
            size = static_cast<uint32_t>(context.layout(found.type)->size *
                                         found.count);
        if (!holds_value(context, from, found)) {
            (void)stated(at, "subobject is not initialized");
            return false;
        }
        bool reference = found.kind == ValuePlace::Kind::Reference;
        if (reference || (found.kind == ValuePlace::Kind::Scalar &&
                          found.type.as_pointer())) {
            Evaluated address =
                constant_address(memory.address_at(from.bytes + found.offset),
                                 at, self, place, reference);
            if (!address)
                return false;
            memory.hold_address(memory.kept(block).bytes + found.offset,
                                address.value);
        }
        if (found.kind == ValuePlace::Kind::Scalar &&
            found.type.as_member_pointer() &&
            /* (a pointer to a member function has 16 bytes, its value the
               first 8) */
            !constant_member(member_held(raw_bytes(from.bytes + found.offset,
                                                   std::min(size, 8U)),
                                         found.type),
                             at))
            return false;
        if (found.is_mutable && place.base() == Base::Object && self)
            memset(memory.kept(block).mask + found.offset, 0, size);
        return true;
    };
    uint32_t unions = 0;
    if (!each_value(context, type, 0, from, unions, false, visit))
        return {};
    return value(block);
}

} // namespace cplusplus::sema

} // extern "C++"
