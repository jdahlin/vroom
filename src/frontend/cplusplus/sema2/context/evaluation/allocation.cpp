/*
 * allocation.cpp: new-expressions and delete-expressions in constant
 * evaluation ([expr.const]/5.17, /5.18).
 */
#include "evaluator.h"

namespace cplusplus::sema2
{

/* [new.delete.single], [new.delete.array]: a replaceable global function */
static bool replaceable(Function f)
{
    return f.scope().is_global();
}

/* whether `f` is declared in std or a namespace of it */
static bool of_std(Function f)
{
    Scope region = f.scope();
    while (auto owner = region.owner()) {
        if (auto in = owner->as_namespace(); in && in->is_std())
            return true;
        region = owner->scope();
    }
    return false;
}

/* [expr.new] */
Evaluated Evaluator::allocate(Expression e)
{
    NewForm form = e.new_form();
    Function function = e.allocation_function();
    /* [expr.const]/5.17 */
    if (form.reserved && frame.function && of_std(*frame.function))
        return unsupported(e, "a placement new-expression of std's");
    if (form.reserved)
        return stated(e, "this placement new expression is not supported in "
                         "constant expressions");
    if (!replaceable(function))
        return stated(e, "call to a class-specific 'operator new'");
    uint32_t mark = memory.top();
    for (uint32_t i = 0; i < form.placement; i++) {
        Expression argument = e.operand(e.placement_start() + i);
        if (argument.is_prvalue()) {
            if (Evaluated given = discard(argument); !given)
                return given;
        } else if (Evaluated given = locate(argument); !given) {
            return given;
        }
    }
    Type element = e.type().as_pointer()->pointee();
    Type whole = element;
    uint64_t count = 1;
    bool array = false;
    if (auto bound = e.element_count()) {
        Evaluated given = prvalue(*bound);
        if (!given)
            return given;
        auto layout = context.layout(element);
        /* [expr.new]/9: an erroneous bound */
        if (!layout ||
            (layout->size && given.value > object_size_limit / layout->size)) {
            if (form.may_be_null)
                return value(ConstantAddress{});
            return stated(*bound, "cannot allocate array; evaluated array "
                                  "bound is too large");
        }
        count = given.value;
        whole = context.array_of(element, static_cast<uint32_t>(count));
        array = true;
    }
    if (!end_full_expression(mark, e))
        return {};
    auto layout = context.layout(whole);
    auto unions = union_objects(whole);
    if (!layout || !unions || has_virtual_base(whole) ||
        layout->size > object_size_limit)
        return unsupported(e, "an allocation of this type");
    auto made =
        memory.allocate(whole.stored(), static_cast<uint32_t>(layout->size),
                        *unions, e.index(), array);
    if (!made)
        return unsupported(e, "so many objects");
    /* /22: none: the object is default-initialized */
    auto initializer = e.object_initializer();
    Type object = innermost_element(whole);
    uint64_t each = context.layout(object)->size;
    uint64_t objects = 1;
    if (each)
        objects = layout->size / each;
    for (uint64_t i = 0; i < objects; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        uint32_t temporaries = memory.top();
        ConstantAddress place = made->moved(static_cast<uint32_t>(i * each));
        bool whole_one = false;
        if (initializer)
            whole_one = initialize(place, object, *initializer);
        else
            whole_one = default_initialize(place, object, e);
        if (!whole_one || !end_full_expression(temporaries, e))
            return {};
    }
    return value(*made);
}

/* [expr.delete] */
Evaluated Evaluator::deallocate(Expression e)
{
    DeleteForm form = e.delete_form();
    Expression operand = e.operand();
    Evaluated pointer = prvalue(operand);
    if (!pointer)
        return pointer;
    ConstantAddress at = pointer.address();
    if (at.is_null())
        return value(0);
    Optional<uint32_t> place;
    if (at.base() == Base::Object) {
        place = memory.find(at.number());
        if (!place)
            return stated(e, "delete of pointer that has already been "
                             "deleted");
    }
    if (!place || !ConstantMemory::allocated(*place))
        return stated(e, "delete of pointer that does not point to a "
                         "heap-allocated object");
    ConstantMemory::Allocation allocation = memory.allocation(*place);
    if (allocation.deleting)
        return stated(e, "destruction of object that is already being "
                         "destroyed");
    if (allocation.array != form.array)
        return stated(e, "array and non-array forms of new and delete do not "
                         "match");
    Type whole = context.bound_type(allocation.object.block.type);
    Type pointee = operand.type().as_pointer()->pointee();
    Type object = whole;
    if (auto array = whole.as_array(); array && allocation.array)
        object = array->element();
    bool exact = object.unqualified() == pointee.unqualified();
    /* [expr.delete]/3 */
    if (!exact) {
        auto c = pointee.as_class();
        if (form.array || !c || !form.virtual_)
            return stated(e, "delete of object through pointer to a "
                             "different type");
    } else if (at.offset() != 0) {
        return stated(e, "delete of pointer to subobject");
    }
    if (!form.virtual_ && !replaceable(e.deallocation_function()))
        return stated(e, "call to a class-specific 'operator delete'");
    memory.allocation(*place).deleting = true;
    if (!destroy(ConstantAddress::of_object(allocation.object.serial), whole,
                 e))
        return {};
    memory.end(*place);
    return value(0);
}

} // namespace cplusplus::sema2
