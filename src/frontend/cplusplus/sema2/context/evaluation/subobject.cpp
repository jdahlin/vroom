/*
 * subobject.cpp: the subobjects of an object (subobject.h).
 */
#include "subobject.h"

#include <algorithm>
#include <bit>
#include <string.h>

namespace cplusplus::sema2
{

static constexpr uint32_t union_limit = 1U << 20;

Optional<uint32_t> union_objects(Type type)
{
    uint64_t count = 1;
    while (auto array = type.as_array()) {
        if (array->has_bound())
            count *= array->bound();
        type = array->element();
    }
    auto c = type.as_class();
    if (!c || !c->union_objects())
        return 0U;
    if (count > union_limit || count * c->union_objects() > union_limit)
        return none_value;
    return static_cast<uint32_t>(count * c->union_objects());
}

uint64_t value_at(const Context &context, const ConstantView &view,
                  uint32_t offset, Type type, Optional<DataMember> bit_field)
{
    FundamentalType which = type.representation();
    uint64_t raw = 0;
    uint64_t size = sizeof raw;
    if (!type.as_reference())
        size = context.layout(type)->size;
    memcpy(&raw, view.bytes + offset, std::min(size, uint64_t{sizeof raw}));
    if (which == FundamentalType::Float)
        return std::bit_cast<uint64_t>(static_cast<double>(
            std::bit_cast<float>(static_cast<uint32_t>(raw))));
    if (which == FundamentalType::Double || which == FundamentalType::None)
        return raw;
    if (bit_field) {
        unsigned above = 64U - bit_field->bit_width();
        raw = raw >> bit_field->bit_shift() << above;
        if (context.is_signed(which))
            return static_cast<uint64_t>(static_cast<int64_t>(raw) >> above);
        return raw >> above;
    }
    return context.integral_value(raw, which);
}

bool is_scalar_value(Type type)
{
    return type.is_integral() || type.is_floating_point() ||
           type.is_enumeration() || type.as_pointer() ||
           type.as_member_pointer() ||
           type.fundamental_type() == FundamentalType::StdNullptrT;
}

bool same_object_type(Type a, Type b)
{
    StoredType s = a.stored();
    StoredType t = b.stored();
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
                    Optional<const uint16_t &> active, FoundSubobject &found)
        : context(context), target(target), active(active), found(found)
    {
    }
    /* `offset` into the object of `type` at `base` */
    bool in(Type type, uint32_t base, uint32_t offset)
    {
        if (!offset && same_object_type(type, target)) {
            found.first = base;
            found.count = 1U;
            return true;
        }
        if (auto array = type.as_array())
            return in_array(*array, base, offset);
        if (auto c = type.as_class())
            return in_class(*c, base, offset);
        if (auto vector = type.as_vector())
            return in_vector(*vector, base, offset);
        return false;
    }

  private:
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
        if (i * size == offset && same_object_type(element, target)) {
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
            offset % layout->size || offset / layout->size >= vector.lanes())
            return false;
        found.first = base + offset;
        found.count = 1U;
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
            if (layout && offset >= at &&
                (offset - at < layout->size || !layout->size)) {
                uint32_t own = found.union_;
                bool there = in(type, base + at, offset - at);
                if (there && c.key() == ClassKey::Union)
                    found.path += position;
                if (there && (!only || *only == position))
                    return true;
                if (there)
                    found.inactive = c;
                found.path = 0;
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
};

} // namespace

bool find_subobject(const Context &context, Type root, uint32_t offset,
                    Type target, Optional<const uint16_t &> active,
                    FoundSubobject &found)
{
    return SubobjectSearch(context, target, active, found).in(root, 0, offset);
}

/* an object of `type` has a value to read: no empty class or union, nor one
   of only such members ([expr.const]/5.9: a copy of it reads nothing) */
static bool holds_value(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
    auto c = type.as_class();
    if (!c || c->is_polymorphic())
        return true;
    for (BaseClass base : c->bases())
        if (holds_value(Type::of_class(base.base)))
            return true;
    bool holds = false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            holds = holds || holds_value(member->type());
    return holds;
}

static bool has_mutable(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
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
                    (member->is_mutable() && holds_value(member->type())) ||
                    has_mutable(member->type());
    return found;
}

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
        reads = (member->is_mutable() && holds_value(member->type())) ||
                reads_mutable(context, member->type(),
                              offset - static_cast<uint32_t>(member->offset()),
                              target);
    }
    return reads;
}

} // namespace cplusplus::sema2
