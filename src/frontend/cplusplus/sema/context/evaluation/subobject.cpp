/*
 * subobject.cpp: the subobjects of an object (subobject.h).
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

static constexpr uint32_t union_limit = 1U << 20;

/* [class.union] */
Optional<uint32_t> union_objects(Type type)
{
    uint64_t count = 1;
    type = type.atomic_value();
    while (auto array = type.as_array()) {
        if (array->has_bound())
            count *= array->bound();
        type = array->element().atomic_value();
    }
    auto c = type.as_class();
    if (!c || !c->union_objects())
        return 0U;
    if (count > union_limit || count * c->union_objects() > union_limit)
        return none_value;
    return static_cast<uint32_t>(count * c->union_objects());
}

uint32_t count_union_objects(Class c)
{
    uint32_t count = 0;
    if (c.key() == ClassKey::Union)
        count = 1;
    for (BaseClass base : c.bases())
        count += base.base.union_objects();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            count = std::min(
                count + union_objects(member->type()).value_or(unkept_unions),
                unkept_unions);
    return count;
}

bool holds_address(const Context &context, Type type)
{
    if (type.as_pointer() || type.as_reference() || type.as_block_pointer())
        return true;
    return type.as_member_pointer() && context.layout(type)->size < 8;
}

/* [basic.types] */
ConstantValue value_at(const Context &context, const ConstantView &view,
                       uint32_t offset, Type type,
                       Optional<DataMember> bit_field)
{
    FundamentalType which = type.representation();
    if (which == FundamentalType::LongDouble ||
        which == FundamentalType::Float128)
        return context.read_floating(view.bytes + offset, which);
    if (bit_field && is_big_integer(which))
        return context.kept_big_integer(
            big_field_bits(view.bytes + offset, *bit_field,
                           context.is_signed(which)),
            which);
    common::UInt128 raw = 0;
    uint64_t size = context.pointer_layout().size;
    if (!type.as_reference())
        size = context.layout(type)->size;
    memcpy(&raw, view.bytes + offset, std::min(size, uint64_t{sizeof raw}));
    auto low = static_cast<uint64_t>(raw);
    if (holds_address(context, type))
        return ConstantValue::of(context.constants.address_held(low));
    if (is_half_format(which))
        return ConstantValue::of(
            context.half_kept(static_cast<uint16_t>(low), which));
    if (which == FundamentalType::Float)
        return ConstantValue::of(
            common::kept_of_float(static_cast<uint32_t>(low)));
    if (which == FundamentalType::Double || which == FundamentalType::None)
        return ConstantValue::of(low);
    if (bit_field) {
        unsigned above = 128U - bit_field->bit_width();
        raw = raw >> bit_field->bit_shift() << above;
        if (context.is_signed(which))
            raw = static_cast<common::UInt128>(
                static_cast<common::Int128>(raw) >> above);
        else
            raw >>= above;
    }
    if (is_big_integer(which))
        return context.kept_big_integer(
            common::BigInteger::of_bytes(view.bytes + offset,
                                         context.width(which),
                                         context.is_signed(which)),
            which);
    if (has_two_words(which))
        return ConstantValue::of_bits(raw);
    low = static_cast<uint64_t>(raw);
    if (bit_field)
        return ConstantValue::of(low);
    return ConstantValue::of(context.integral_value(low, which));
}

bool is_scalar_value(Type type)
{
    type = type.atomic_value();
    return type.is_integral() || type.is_floating_point() ||
           type.is_enumeration() || type.as_pointer() ||
           type.as_member_pointer() || type.as_block_pointer() ||
           type.fundamental_type() == FundamentalType::StdNullptrT;
}

/* [basic.lval] */
bool same_object_type(Type a, Type b)
{
    /* ([ext:clang_atomic]: an _Atomic object holds one of its value's type) */
    StoredType s = a.atomic_value().stored();
    StoredType t = b.atomic_value().stored();
    s.cv = {};
    t.cv = {};
    if (s == t)
        return true;
    if (s.form != TypeForm::Compound || t.form != TypeForm::Compound)
        return false;
    if (a.as_pointer() && b.as_pointer())
        return true;
    auto x = a.as_array();
    auto y = b.as_array();
    if (!x || !y || !same_object_type(x->element(), y->element()))
        return false;
    return !x->has_bound() || !y->has_bound() || x->bound() == y->bound();
}

namespace
{

/* one search, down from the object to the subobject */
class SubobjectSearch
{
  public:
    SubobjectSearch(const Context &context, Type target,
                    Optional<const uint16_t &> active, FoundSubobject &found,
                    Optional<uint32_t> through)
        : context(context), target(target), active(active), found(found),
          through(through)
    {
    }
    /* `offset` into the object of `type` at `base` */
    bool in(Type type, uint32_t base, uint32_t offset)
    {
        if (!offset && same_object_type(type, target) && reached()) {
            found.first = base;
            found.count = 1U;
            return true;
        }
        type = type.atomic_value();
        if (auto array = type.as_array())
            return in_array(*array, base, offset);
        if (auto c = type.as_class())
            return in_class(*c, base, offset);
        if (auto vector = type.as_vector())
            return in_vector(*vector, base, offset);
        if (auto complex = type.as_complex())
            return in_complex(complex->part(), base, offset);
        return false;
    }

  private:
    /* it is on the way asked for */
    bool reached() const
    {
        return !through ||
               ConstantAddress().through_union(taken).union_path() == *through;
    }
    bool in_array(ArrayType array, uint32_t base, uint32_t offset)
    {
        Type element = array.element();
        auto layout = context.layout(element);
        if (!layout || !layout->size)
            return false;
        auto size = static_cast<uint32_t>(layout->size);
        uint32_t i = offset / size;
        if (array.has_bound() && i >= array.bound())
            return false;
        uint32_t skipped = i * union_objects(element).value_or(0);
        found.union_ += skipped;
        if (i * size == offset && same_object_type(element, target) &&
            reached()) {
            found.first = base;
            found.count = none_value;
            if (array.has_bound())
                found.count = array.bound();
            return true;
        }
        if (in(element, base + i * size, offset - i * size))
            return true;
        found.union_ -= skipped;
        return false;
    }
    /* [ext:gnu_vector_size]: a lane, no element of an array */
    bool in_vector(VectorType vector, uint32_t base, uint32_t offset)
    {
        auto layout = context.layout(vector.element());
        if (!layout || !same_object_type(vector.element(), target) ||
            offset % layout->size || offset / layout->size >= vector.lanes() ||
            !reached())
            return false;
        found.first = base + offset;
        found.count = 1U;
        return true;
    }
    /* [ext:gnu_complex]: the two parts, as an array's elements */
    bool in_complex(Type part, uint32_t base, uint32_t offset)
    {
        auto layout = context.layout(part);
        if (!layout || !same_object_type(part, target) ||
            offset % layout->size || offset / layout->size >= 2 || !reached())
            return false;
        found.first = base;
        found.count = 2U;
        return true;
    }
    bool in_class(Class c, uint32_t base, uint32_t offset)
    {
        uint32_t before = found.union_;
        Optional<uint16_t> only;
        if (c.key() == ClassKey::Union) {
            if (active)
                only = (&*active)[found.union_];
            found.union_++;
        }
        for (BaseClass direct : c.bases()) {
            auto at = static_cast<uint32_t>(direct.offset);
            if (offset >= at && offset - at < direct.base.size() &&
                in(Type::of_class(direct.base), base + at, offset - at))
                return true;
            found.union_ += direct.base.union_objects();
        }
        uint16_t position = 0;
        for (Declaration d : c.members()) {
            auto member = d.as_data_member();
            if (!member)
                continue;
            position++;
            Type type = member->type();
            auto at = static_cast<uint32_t>(member->offset());
            auto layout = context.layout(type);
            /* (a flexible array member's is the rest of the storage) */
            auto array = type.as_array();
            bool rest = array && !array->has_bound();
            if (offset >= at &&
                (rest ||
                 (layout && (offset - at < layout->size || !layout->size)))) {
                uint32_t own = found.union_;
                uint32_t before_member = taken;
                if (c.key() == ClassKey::Union)
                    taken += position;
                bool there = in(type, base + at, offset - at);
                taken = before_member;
                if (there && c.key() == ClassKey::Union) {
                    found.path += position;
                    if (!found.holder) {
                        found.holder = c;
                        found.holder_offset = base;
                        found.holder_position = position;
                        found.holds_whole =
                            offset == at && same_object_type(type, target);
                    }
                }
                if (there && (!only || *only == position))
                    return true;
                if (there)
                    found.inactive = c;
                found.path = 0;
                found.holder = none_value;
                found.union_ = own;
            }
            found.union_ += union_objects(type).value_or(0);
        }
        found.union_ = before;
        return false;
    }
    const Context &context;
    Type target;
    Optional<const uint16_t &> active;
    FoundSubobject &found;
    Optional<uint32_t> through;
    /* the union members' positions down to here, added up */
    uint32_t taken = 0;
};

} // namespace

/* [intro.object] */
bool find_subobject(const Context &context, Type root, uint32_t offset,
                    Type target, Optional<const uint16_t &> active,
                    FoundSubobject &found, Optional<uint32_t> through)
{
    return SubobjectSearch(context, target, active, found, through)
        .in(root, 0, offset);
}

/* `byte` is of the objects looked for, and `edge` where they begin or end */
static void objects_with(const Context &context, Type type, uint32_t base,
                         uint32_t byte, uint32_t edge, OwnedArray<Type> &found)
{
    auto layout = context.layout(type);
    if (!layout || byte < base || byte - base >= layout->size)
        return;
    auto size = static_cast<uint32_t>(layout->size);
    if (edge == base || (edge > byte && edge == base + size))
        found.append(type);
    type = type.atomic_value();
    if (auto array = type.as_array()) {
        auto element = context.layout(array->element());
        if (!element || !element->size)
            return;
        uint32_t before = (byte - base) % static_cast<uint32_t>(element->size);
        objects_with(context, array->element(), byte - before, byte, edge,
                     found);
        return;
    }
    auto c = type.as_class();
    if (!c)
        return;
    for (BaseClass direct : c->bases())
        objects_with(context, Type::of_class(direct.base),
                     base + static_cast<uint32_t>(direct.offset), byte, edge,
                     found);
    for (Declaration d : c->members())
        if (auto member = d.as_data_member(); member && !member->bit_width())
            objects_with(context, member->type(),
                         base + static_cast<uint32_t>(member->offset()), byte,
                         edge, found);
}

void objects_at(const Context &context, Type root, uint32_t offset,
                bool past_end, OwnedArray<Type> &found)
{
    uint32_t byte = offset;
    if (past_end && offset)
        byte--;
    objects_with(context, root, 0, byte, offset, found);
}

namespace
{

/* the base class or the member of a class a subobject is in */
struct ClassPart {
    Optional<Type> type;
    uint32_t offset = 0;
    Optional<DataMember> member;
    /* the union members on the way from there */
    uint32_t through = 0;
};

/* whether the object of `type` at `offset` has `wanted` */
bool holds(const Context &context, Type type, uint32_t offset,
           Designated wanted, Optional<uint32_t> through)
{
    auto layout = context.layout(type);
    if (!layout || wanted.offset < offset ||
        wanted.offset - offset >= layout->size)
        return false;
    FoundSubobject found;
    return find_subobject(context, type, wanted.offset - offset, wanted.type,
                          none_value, found, through);
}

/* (`through` as find_subobject's: what is left of it within the part) */
ClassPart part_with(const Context &context, Class c, Designated wanted,
                    Optional<uint32_t> through = none_value)
{
    for (BaseClass base : c.bases()) {
        Type type = Type::of_class(base.base);
        auto offset = static_cast<uint32_t>(base.offset);
        if (holds(context, type, offset, wanted, through))
            return {.type = type,
                    .offset = offset,
                    .member = none_value,
                    .through = through.value_or(0)};
    }
    uint32_t position = 0;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member()) {
            position++;
            Optional<uint32_t> within = through;
            if (through && c.key() == ClassKey::Union) {
                if (*through < position)
                    break;
                within = *through - position;
            }
            auto offset = static_cast<uint32_t>(member->offset());
            if (holds(context, member->type(), offset, wanted, within))
                return {.type = member->type(),
                        .offset = offset,
                        .member = member,
                        .through = within.value_or(0)};
        }
    return {};
}

} // namespace

Divergence divergence(const Context &context, Type root, Designated a,
                      Designated b)
{
    Type type = root;
    while (true) {
        for (Designated one : {a, b})
            if (!one.offset && same_object_type(type, one.type))
                return Divergence::None;
        if (auto array = type.as_array()) {
            type = array->element();
            auto layout = context.layout(type);
            if (!layout || !layout->size ||
                a.offset / layout->size != b.offset / layout->size)
                return Divergence::None;
            a.offset %= static_cast<uint32_t>(layout->size);
            b.offset %= static_cast<uint32_t>(layout->size);
            continue;
        }
        auto c = type.as_class();
        if (!c)
            return Divergence::None;
        ClassPart x = part_with(context, *c, a);
        ClassPart y = part_with(context, *c, b);
        if (!x.type || !y.type)
            return Divergence::None;
        if (x.member && y.member && !(*x.member == *y.member)) {
            if (c->key() == ClassKey::Union ||
                Declaration(*x.member).member_access() ==
                    Declaration(*y.member).member_access())
                return Divergence::None;
            return Divergence::Access;
        }
        if (x.member.has_value() != y.member.has_value())
            return Divergence::BaseAndMember;
        if (!x.member &&
            (x.offset != y.offset || !same_object_type(*x.type, *y.type)))
            return Divergence::Bases;
        type = *x.type;
        a.offset -= x.offset;
        b.offset -= y.offset;
    }
}

bool designator_steps(const Context &context, Type root, Designated wanted,
                      bool &past_end, uint32_t through,
                      OwnedArray<DesignatorStep> &steps)
{
    if (auto whole = context.layout(wanted.type);
        past_end && whole && wanted.offset >= whole->size)
        wanted.offset -= static_cast<uint32_t>(whole->size);
    Type type = root;
    while (wanted.offset || !same_object_type(type, wanted.type)) {
        if (auto array = type.as_array()) {
            type = array->element();
            auto layout = context.layout(type);
            if (!layout || !layout->size)
                return false;
            auto size = static_cast<uint32_t>(layout->size);
            uint32_t index = wanted.offset / size;
            wanted.offset %= size;
            if (past_end && !wanted.offset &&
                same_object_type(type, wanted.type)) {
                index++;
                past_end = false;
            }
            steps.append({.element = index});
            continue;
        }
        auto c = type.as_class();
        if (!c)
            return false;
        ClassPart part = part_with(context, *c, wanted, through);
        if (!part.type)
            return false;
        type = *part.type;
        wanted.offset -= part.offset;
        through = part.through;
        if (part.member)
            steps.append({.member = part.member});
        else
            steps.append({.base = type.as_class()});
    }
    return true;
}

void append_designator(const Context &context, DiagnosticText &out, Type root,
                       Designated wanted, bool past_end, uint32_t through)
{
    OwnedArray<DesignatorStep> steps;
    bool found =
        designator_steps(context, root, wanted, past_end, through, steps);
    bool in_base = false;
    for (const DesignatorStep &step : steps) {
        if (!step.member && !step.base) {
            out.append("[");
            out.append_integer(step.element, false);
            out.append("]");
            continue;
        }
        /* (an unnamed member: an anonymous union's members are its class's) */
        if (step.member && step.member->name() == Name(0))
            continue;
        if (!in_base)
            out.append(".");
        in_base = !step.member;
        if (step.member) {
            context.append_name(out, step.member->name());
        } else {
            context.append_name(out, step.base->name());
            out.append("::");
        }
    }
    if (found && past_end)
        out.append(" + 1");
}

/* an object of `type` has a value to read: no empty class or union, nor a
   class of only such members ([expr.const]/5.9: a copy of it reads nothing;
   [class.copy.ctor]/15: a union's copies its object representation) */
bool holds_value(Type type)
{
    type = type.element_type();
    auto c = type.as_class();
    if (!c || c->is_polymorphic())
        return true;
    if (c->key() == ClassKey::Union)
        return !c->is_empty();
    for (BaseClass base : c->bases())
        if (holds_value(Type::of_class(base.base)))
            return true;
    bool holds = false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            holds = holds || holds_value(member->type());
    return holds;
}

/* [expr.const] */
bool has_mutable(Type type)
{
    type = type.element_type();
    auto c = type.as_class();
    if (!c)
        return false;
    for (BaseClass base : c->bases())
        if (has_mutable(Type::of_class(base.base)))
            return true;
    bool found = false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            found = found ||
                    (member->is_mutable() && (c->key() == ClassKey::Union ||
                                              holds_value(member->type()))) ||
                    has_mutable(member->type());
    return found;
}

/* [expr.const] */
bool reads_mutable(const Context &context, Type root, uint32_t offset,
                   Type target)
{
    if (!has_mutable(root))
        return false;
    if (offset == 0 && same_object_type(root, target))
        return true;
    if (auto array = root.as_array()) {
        auto layout = context.layout(array->element());
        return layout && layout->size &&
               reads_mutable(context, array->element(),
                             offset % static_cast<uint32_t>(layout->size),
                             target);
    }
    Class c = *root.as_class();
    for (BaseClass base : c.bases()) {
        auto layout = context.layout(Type::of_class(base.base));
        if (layout && offset >= base.offset &&
            offset < base.offset + layout->size &&
            reads_mutable(context, Type::of_class(base.base),
                          offset - static_cast<uint32_t>(base.offset), target))
            return true;
    }
    bool reads = false;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (reads || !member || member->type().as_reference())
            continue;
        auto layout = context.layout(member->type());
        if (!layout || offset < member->offset() ||
            offset >= member->offset() + layout->size)
            continue;
        reads = (member->is_mutable() &&
                 (c.key() == ClassKey::Union || holds_value(member->type()))) ||
                reads_mutable(context, member->type(),
                              offset - static_cast<uint32_t>(member->offset()),
                              target);
    }
    return reads;
}

/* [dcl.init] */
bool zero_initializes(Type type)
{
    type = type.element_type();
    if (auto pointer = type.as_member_pointer())
        return pointer->to_function();
    auto c = type.as_class();
    if (!c)
        return true;
    if (!c->has_trivial_default_constructor() || c->has_virtual_bases())
        return false;
    for (BaseClass base : c->bases())
        if (!zero_initializes(Type::of_class(base.base)))
            return false;
    bool zero = true;
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (member && !zero_initializes(member->type())) {
            zero = false;
            break;
        }
    }
    return zero;
}

} // namespace cplusplus::sema

} // extern "C++"
