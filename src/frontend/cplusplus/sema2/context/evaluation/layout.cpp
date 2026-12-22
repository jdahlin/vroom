/*
 * layout.cpp: the slots of an object (layout.h).
 */
#include "layout.h"

namespace cplusplus::sema2
{

static constexpr uint32_t slot_limit = 64;

bool holds_value(Type type)
{
    if (auto reference = type.as_reference())
        type = reference->referred();
    return type.is_integral() || type.is_enumeration() ||
           type.is_floating_point() || type.as_pointer();
}

Optional<uint32_t> class_slot_count(Class c)
{
    /* (a virtual table pointer is no slot of the model) */
    if (c.is_dynamic())
        return none_value;
    uint32_t count = 0;
    for (BaseClass base : c.bases()) {
        auto inner = class_slot_count(base.base);
        if (!inner || *inner > slot_limit - count)
            return none_value;
        count += *inner;
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (member->bit_width() || member->type().as_reference())
            return none_value;
        auto inner = slot_count(member->type());
        if (!inner || *inner > slot_limit - count)
            return none_value;
        count += *inner;
    }
    /* (an object of an empty class is one all the same) */
    if (!count)
        return 1U;
    return count;
}

Optional<uint32_t> slot_count(Type type)
{
    if (type.as_reference() || holds_value(type))
        return 1U;
    if (auto c = type.as_class())
        return class_slot_count(*c);
    return none_value;
}

Optional<uint32_t> base_slot(Class c, Class base)
{
    uint32_t offset = 0;
    for (BaseClass direct : c.bases()) {
        if (Declaration(direct.base) == Declaration(base))
            return offset;
        if (auto inner = base_slot(direct.base, base))
            return offset + *inner;
        auto count = class_slot_count(direct.base);
        if (!count)
            return none_value;
        offset += *count;
    }
    return none_value;
}

Optional<uint32_t> member_slot(Class c, Declaration member)
{
    uint32_t offset = 0;
    for (BaseClass base : c.bases()) {
        if (auto inner = member_slot(base.base, member))
            return offset + *inner;
        auto count = class_slot_count(base.base);
        if (!count)
            return none_value;
        offset += *count;
    }
    for (Declaration d : c.members()) {
        auto data = d.as_data_member();
        if (!data)
            continue;
        if (Declaration(*data) == member)
            return offset;
        auto count = slot_count(data->type());
        if (!count)
            return none_value;
        offset += *count;
    }
    return none_value;
}

} // namespace cplusplus::sema2
