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
    if (!e.element_count() && at.base() == Base::Object) {
        memory.revive(at.number());
        /* [basic.life]: an element of std::allocator's storage begins */
        /* (within an element that has begun it is a subobject's) */
        if (Optional<uint32_t> place = memory.find(at.number()))
            if (Optional<uint32_t> element =
                    memory.element_of(*place, at.offset());
                element && !memory.lifetime(*place, *element)) {
                auto held = context.bound_type(memory[*place].block.type);
                if (at.offset() % memory.allocation(*place).stride ||
                    held.as_array()->element().unqualified() !=
                        type.unqualified())
                    return unsupported(e, "a construction here");
                memory.lifetime(*place, *element) = 1;
            }
    }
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

/* [basic.stc.dynamic.allocation]: `f` is a replaceable global operator new
   or delete: the size or the pointer, then alignment, size or nothrow tag,
   none a placement's */
static bool replaceable_global(Function f)
{
    if (!f.name().is_allocation() || !f.scope().is_global() ||
        f.specialization() || f.parameters().variadic() ||
        f.parameters().empty())
        return false;
    uint32_t i = 0;
    for (Parameter parameter : f.parameters()) {
        Type type = parameter.type;
        if (i++ && !type.as_enumeration() && !type.as_reference() &&
            !(f.name().is_deallocation() && !type.as_pointer()))
            return false;
    }
    return true;
}

/* [expr.const]: a call of a replaceable operator new or delete is constant
   evaluation's own; of another global one, an ordinary call (none) */
Optional<Evaluated> Evaluator::replaced_allocation(Expression e, Function f)
{
    if (!replaceable_global(f))
        return none_value;
    return allocation_call(e, f);
}

/* [allocator.members]: std::allocator<T>::allocate and deallocate, whose
   calls of operator new and delete constant evaluation allows */
bool Evaluator::begins_allocation(Function f) const
{
    auto c = f.object_class();
    if (!c || !of_std(f) || c->name() != context.name_of("allocator"))
        return false;
    return f.name() == context.name_of("allocate") ||
           f.name() == context.name_of("deallocate");
}

/* [expr.const], [allocator.members]: a call of a replaceable operator new or
   delete, which std::allocator's functions alone may make */
Evaluated Evaluator::allocation_call(Expression e, Function f)
{
    bool deleting = f.name().is_deallocation();
    if (!allocating) {
        if (deleting)
            return misallocated(e, "subexpression not valid in a constant "
                                   "expression");
        return misallocated(e,
                            "cannot allocate untyped memory in a constant "
                            "expression; use 'std::allocator<T>::allocate' to "
                            "allocate memory of type 'T'");
    }
    Evaluated given = prvalue(e.argument(0));
    if (!given)
        return given;
    uint32_t mark = memory.top();
    for (uint32_t i = 1; i < e.argument_count(); i++)
        if (Evaluated other = discard(e.argument(i)); !other)
            return other;
    if (!end_full_expression(mark, e))
        return {};
    if (deleting)
        return allocator_deallocate(e, given.address());
    Type element = *allocating;
    auto layout = context.layout(element);
    if (!layout || !layout->size)
        return unsupported(e, "an allocation of this type");
    if (given.value % layout->size)
        return unsupported(e, "an allocation of this size");
    if (given.value > object_size_limit)
        return misallocated(
            e, "cannot allocate array; evaluated array bound is too "
               "large");
    auto count = static_cast<uint32_t>(given.value / layout->size);
    Type whole = context.array_of(element, count);
    auto unions = union_objects(whole);
    if (!unions || has_virtual_base(whole))
        return unsupported(e, "an allocation of this type");
    auto made =
        memory.allocate(whole.stored(), static_cast<uint32_t>(given.value),
                        *unions, e.index(), true);
    if (!made)
        return unsupported(e, "so many objects");
    memory.make_storage(*memory.find(made->number()), count,
                        static_cast<uint32_t>(layout->size));
    return value(*made);
}

/* [allocator.members]: deallocate ends the storage, whatever lives there */
Evaluated Evaluator::allocator_deallocate(Expression e, ConstantAddress at)
{
    if (at.is_null())
        return misallocated(
            e, "'std::allocator<...>::deallocate' used to delete a "
               "null pointer");
    Optional<uint32_t> place;
    if (at.base() == Base::Object) {
        place = memory.find(at.number());
        if (!place)
            return misallocated(e, "delete of pointer that has already been "
                                   "deleted");
    }
    if (!place || !ConstantMemory::allocated(*place))
        return misallocated(e, "delete of pointer that does not point to a "
                               "heap-allocated object");
    if (!memory.allocation(*place).storage)
        return misallocated(e,
                            "'std::allocator<...>::deallocate' used to delete "
                            "pointer to object allocated with 'new'");
    if (at.offset())
        return misallocated(e, "delete of pointer to subobject");
    memory.end(*place);
    return value(0);
}

/* [allocator.members], /6: what operator new gave std::allocator, converted
   back to a pointer to its value type */
Evaluated Evaluator::cast_storage(Expression e)
{
    Evaluated operand = prvalue(e.operand());
    if (!operand)
        return operand;
    ConstantAddress at = operand.address();
    Type wanted = e.type().as_pointer()->pointee();
    if (at.base() == Base::Object && !at.offset())
        if (Optional<uint32_t> place = memory.find(at.number()))
            if (ConstantMemory::allocated(*place) &&
                memory.allocation(*place).storage &&
                context.bound_type(memory[*place].block.type)
                        .as_array()
                        ->element()
                        .unqualified() == wanted.unqualified())
                return operand;
    return violated(Violation::CastFromVoid, e);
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
    if (allocation.storage)
        return misallocated(
            e, "'delete' used to delete pointer to object allocated "
               "with 'std::allocator<...>::allocate'");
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
    if (Optional<uint32_t> element = memory.element_of(place, at.offset()))
        if (layout->size == memory.allocation(place).stride)
            memory.lifetime(place, *element) = 0;
    /* (a whole object's, not a member's at its start) */
    Type held = context.bound_type(memory[place].block.type);
    if (!at.offset() && !held.as_array() &&
        held.unqualified() == type.unqualified()) {
        memory[place].destroyed = false;
        memory.end(place);
    }
    return value(0);
}

} // namespace cplusplus::sema2
