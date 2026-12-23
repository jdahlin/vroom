/*
 * allocation.cpp: new-expressions and delete-expressions in constant
 * evaluation ([expr.const]/5.17, /5.18).
 */
#include "evaluator.h"

namespace cplusplus::sema2
{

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

/* [specialized.construct], [expr.const]/5.18: placement new in std's
   functions: an object made where the argument points */
Evaluated Evaluator::construct_at(Expression e)
{
    Evaluated given = prvalue(e.operand(e.placement_start()));
    if (!given)
        return given;
    ConstantAddress at = given.address();
    Type type = e.type().as_pointer()->pointee();
    auto layout = context.layout(type);
    /* (an element count and a union member to be made active are not
       modelled) */
    if (!e.element_count() && at.base() == Base::Object)
        memory.revive(at.number());
    if (e.element_count() || !layout || at.base() != Base::Object ||
        !memory.find(at.number()))
        return unsupported(e, "a construction here");
    if (!ready(at, e) || !modifiable(e, at))
        return {};
    Optional<ConstantView> in = view(at);
    if (!in || at.offset() + layout->size > in->size || !active(*in, at, type))
        return unsupported(e, "a construction here");
    memset(in->mask + at.offset(), 0, layout->size);
    uint32_t temporaries = memory.top();
    bool made = false;
    if (auto initializer = e.object_initializer())
        made = initialize(at, type, *initializer);
    else
        made = default_initialize(at, type, e);
    if (!made || !end_full_expression(temporaries, e))
        return {};
    return value(at);
}

/* [expr.new] */
Evaluated Evaluator::allocate(Expression e)
{
    NewForm form = e.new_form();
    /* [expr.const]/5.17 */
    if (form.reserved && frame.function && of_std(*frame.function))
        return construct_at(e);
    if (form.reserved)
        return stated(e, "this placement new expression is not supported in "
                         "constant expressions");
    if (!form.replaceable)
        return stated(e, "call to a class-specific 'operator new'");
    uint32_t mark = memory.top();
    for (uint32_t i = 0; i < form.placement; i++) {
        if (Evaluated given = discard(e.operand(e.placement_start() + i));
            !given)
            return given;
    }
    Type element = e.type().as_pointer()->pointee();
    auto initializer = e.object_initializer();
    /* (a new array's clauses, then what every element after them gets) */
    bool listed = initializer && initializer->type().as_array() &&
                  initializer->kind() == ExpressionKind::Aggregate;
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
        if (listed &&
            count * (layout->size /
                     context.layout(innermost_element(element))->size) <
                initializer->argument_count() - 1) {
            if (form.may_be_null)
                return value(ConstantAddress{});
            return stated(*bound, "evaluated array bound is too small to hold "
                                  "the explicitly initialized elements");
        }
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
    /* /22: none: the object is default-initialized (an array's elements
       too) */
    if (!initializer) {
        uint32_t temporaries = memory.top();
        if (!default_initialize(*made, whole, e) ||
            !end_full_expression(temporaries, e))
            return {};
        return value(*made);
    }
    Type object = innermost_element(whole);
    uint64_t each = context.layout(object)->size;
    uint64_t objects = 1;
    if (each)
        objects = layout->size / each;
    for (uint64_t i = 0; i < objects; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        uint32_t temporaries = memory.top();
        Expression given = *initializer;
        if (listed)
            given = initializer->argument(static_cast<uint32_t>(
                std::min<uint64_t>(i, initializer->argument_count() - 1)));
        if (!initialize(made->moved(static_cast<uint32_t>(i * each)), object,
                        given) ||
            !end_full_expression(temporaries, e))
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
    if (!form.virtual_ && !form.replaceable)
        return stated(e, "call to a class-specific 'operator delete'");
    memory.allocation(*place).deleting = true;
    if (!destroy(ConstantAddress::of_object(allocation.object.serial), whole,
                 e))
        return {};
    memory.end(*place);
    return value(0);
}

/* [expr.call], [expr.prim.id.dtor]: a destructor named, or a
   pseudo-destructor, ends the object's lifetime ([basic.life]/1) */
Evaluated Evaluator::end_lifetime(Expression e)
{
    Evaluated located = locate(e.operand());
    if (!located)
        return located;
    ConstantAddress at = located.address();
    if (!ready(at, e) || !modifiable(e, at))
        return {};
    Type type = e.destroyed_type();
    if (e.destroys_virtually()) {
        Optional<DynamicType> dynamic = dynamic_type(e, at);
        if (!dynamic)
            return {};
        at = dynamic->whole;
        type = Type::of_class(dynamic->of);
    }
    auto layout = context.layout(type);
    Optional<ConstantView> in = view(at);
    if (!layout || !in || at.offset() + layout->size > in->size)
        return unsupported(e, "the destruction of this object");
    if (!active(*in, at, type))
        return inactive(e, *in, at);
    if (!destroy(at, type, e))
        return {};
    /* (a destructor's calls may have moved the objects) */
    uint32_t place = *memory.find(at.number());
    memset(memory.view(place).mask + at.offset(), 0, layout->size);
    /* (a whole object's, not a member's at its start) */
    if (!at.offset() &&
        context.bound_type(memory[place].block.type).unqualified() ==
            type.unqualified()) {
        memory[place].destroyed = false;
        memory.end(place);
    }
    return value(0);
}

} // namespace cplusplus::sema2
