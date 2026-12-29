/*
 * dynamic-cast.cpp: [expr.dynamic.cast] in constant evaluation: the casts
 * the operand's dynamic type decides.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

/* the base class subobjects of one class in an object, no base class of it
   virtual */
struct Subobjects {
    uint32_t count = 0;
    /* the last one's place */
    uint64_t offset = 0;
    /* one of them is reached through public base classes alone */
    bool is_public = false;

    /* those of class `wanted` (at `place` only, when given) in the subobject
       of class `in` at `at` */
    void find(Class in, uint64_t at, bool reached, Class wanted,
              Optional<uint64_t> place)
    {
        if (in == wanted && (!place || *place == at)) {
            count++;
            offset = at;
            is_public = is_public || reached;
        }
        for (BaseClass base : in.bases())
            find(base.base, at + base.offset,
                 reached && base.access == MemberAccess::Public, wanted, place);
    }
};

/* [expr.dynamic.cast]/8.1: the subobjects of class `target` that the one of
   class `source` at `place` is a public base class of */
void find_derived(Class in, uint64_t at, Class target, Class source,
                  uint64_t place, Subobjects &found)
{
    if (in == target && at <= place) {
        Subobjects held;
        held.find(target, at, true, source, place);
        if (held.is_public) {
            found.count++;
            found.offset = at;
        }
    }
    for (BaseClass base : in.bases())
        find_derived(base.base, at + base.offset, target, source, place, found);
}

} // namespace

/* [expr.dynamic.cast] */
Evaluated Evaluator::cast_dynamically(Expression e)
{
    bool pointer = e.is_prvalue();
    Expression operand = e.operand();
    Evaluated given;
    if (pointer)
        given = prvalue(operand);
    else
        given = locate(operand);
    if (!given)
        return given;
    ConstantAddress object = given.address();
    if (pointer && object.is_null())
        return given;
    if (!ready(object, e))
        return {};
    Type from = operand.type();
    Type to = e.type();
    if (pointer) {
        from = from.as_pointer()->pointee();
        to = to.as_pointer()->pointee();
    }
    Optional<DynamicType> dynamic = dynamic_type(e, object);
    if (!dynamic)
        return {};
    ConstantAddress whole = dynamic->whole;
    /* /7: "a pointer to the most derived object" */
    if (to.is_void())
        return value(whole);
    auto source = from.as_class();
    auto target = to.as_class();
    if (!source || !target || has_virtual_base(Type::of_class(dynamic->of)))
        return unsupported(e, "this dynamic_cast");
    Subobjects found;
    find_derived(dynamic->of, 0, *target, *source, dynamic->offset, found);
    if (found.count != 1) {
        /* /8.2: a public base class of the most derived object to another */
        Subobjects held;
        held.find(dynamic->of, 0, true, *source, dynamic->offset);
        found = {};
        found.find(dynamic->of, 0, true, *target, none_value);
        if (!held.is_public || found.count != 1 || !found.is_public) {
            /* /9 */
            if (pointer)
                return value(ConstantAddress{});
            return stated(e, "reference dynamic_cast failed");
        }
    }
    return value(whole.moved(static_cast<uint32_t>(found.offset)));
}

} // namespace cplusplus::sema2

} // extern "C++"
