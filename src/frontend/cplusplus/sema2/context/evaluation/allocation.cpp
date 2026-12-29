/*
 * allocation.cpp: new-expressions and delete-expressions in constant
 * evaluation ([expr.const]/5.17, /5.18).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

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
   functions: the object of `type` made where the argument points, a union's
   member there made its active one; none: failed */
Optional<ConstantAddress>
Evaluator::construction_place(Expression e, ConstantAddress at, Type type)
{
    Optional<uint32_t> place;
    if (at.base() == Base::Object) {
        /* [basic.life]: a whole object's lifetime begins again */
        Optional<StoredType> held = memory.type_ended(at.number());
        if (held && !at.offset() &&
            context.unqualified(context.bound_type(*held)) ==
                context.unqualified(type))
            memory.revive(at.number());
        place = memory.find(at.number());
        if (!place) {
            (void)stated(e, "construction of object outside its lifetime is "
                            "not allowed in a constant expression");
            return none_value;
        }
    }
    if (place && !at.is_past_end())
        if (Type held = context.bound_type(memory[*place].block.type);
            ConstantMemory::allocated(*place)) {
            ConstantMemory::Allocation &made = memory.allocation(*place);
            if (made.destroyed && !at.offset() &&
                context.unqualified(held) == context.unqualified(type))
                made.destroyed = false;
            /* an element of std::allocator's storage begins (within an
               element that has begun it is a subobject's) */
            Optional<uint32_t> element = memory.element_of(*place, at.offset());
            if (element && !memory.lifetime(*place, *element) &&
                at.offset() % made.stride == 0 &&
                context.unqualified(held.as_array()->element()) ==
                    context.unqualified(type))
                memory.lifetime(*place, *element) = 1;
        }
    if (auto layout = context.layout(type); layout && place)
        memory.begin_part(at.number(), at.offset(),
                          static_cast<uint32_t>(layout->size));
    if (FoundSubobject variant;
        place &&
        find_subobject(context, context.bound_type(memory[*place].block.type),
                       at.offset(), type, none_value, variant,
                       at.union_path()) &&
        variant.holder && variant.holds_whole) {
        Type holder = Type::of_class(*variant.holder);
        memory.begin_variant(at.number(), variant.holder_offset,
                             own_size(context, holder), class_index(holder));
    }
    if (!ready(at, e) || !modifiable(e, at))
        return none_value;
    ConstantView in = memory.view(*place);
    Type root = context.bound_type(in.type);
    FoundSubobject found;
    if (!find_subobject(context, root, at.offset(), type, none_value, found,
                        at.union_path())) {
        (void)stated(e, "placement new would change type of storage");
        return none_value;
    }
    /* [class.union]/6: the member itself, of a union that is alive */
    if (found.holder && found.holds_whole)
        if (FoundSubobject around;
            find_subobject(context, root, found.holder_offset,
                           Type::of_class(*found.holder), *in.active, around))
            in.active[around.union_] = found.holder_position;
    if (!active(in, at, type)) {
        (void)stated(e, "construction of subobject of an inactive member of a "
                        "union is not allowed in a constant expression");
        return none_value;
    }
    memset(in.mask + at.offset(), 0, context.layout(type)->size);
    return at;
}

/* whether `clause`, a string-literal, initializes several elements of an array
   of `element`s */
static bool initializes_elements(Expression clause, Type element)
{
    Expression from = clause;
    if (clause.kind() == ExpressionKind::LvalueToRvalue)
        from = clause.operand();
    return clause.type().as_array() && !element.as_array() &&
           from.kind() == ExpressionKind::StringLiteral;
}

/* [expr.new]/9.3: the bytes of the elements the clauses of `list` initialize */
uint64_t Evaluator::listed_bytes(Expression list) const
{
    Type element = list.type().as_array()->element();
    uint64_t bytes = 0;
    for (uint32_t i = 0; i + 1 < list.argument_count(); i++) {
        Type type = element;
        if (initializes_elements(list.argument(i), element))
            type = list.argument(i).type();
        bytes += context.layout(type)->size;
    }
    return bytes;
}

/* [expr.new] */
Evaluated Evaluator::allocate(Expression e)
{
    NewForm form = e.new_form();
    /* [expr.const]/5.17 */
    bool constructs =
        form.reserved && (context.has(LanguageFeature::ConstexprPlacementNew) ||
                          (frame.function && of_std(*frame.function)));
    if (form.reserved && !constructs)
        return stated(e, "this placement new expression is not supported in "
                         "constant expressions before C++2c");
    if (!form.replaceable && !constructs)
        return stated(e, "call to a class-specific 'operator new'");
    /* ([impl.clang]: an alignment is no argument of a replaceable one) */
    if (form.replaceable && form.placement &&
        e.operand(e.placement_start()).type().as_enumeration())
        return stated(e, "this placement new expression is not supported in "
                         "constant expressions");
    uint32_t mark = memory.top();
    ConstantAddress storage;
    if (constructs) {
        Evaluated given = prvalue(e.operand(e.placement_start()));
        if (!given)
            return given;
        storage = given.address();
    }
    for (uint32_t i = 0; i < form.placement && !constructs; i++) {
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
        if (listed && count * layout->size < listed_bytes(*initializer)) {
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
    if (has_virtual_base(whole))
        return virtual_base_object(e);
    auto layout = context.layout(whole);
    auto unions = union_objects(whole);
    if (!layout || !unions || layout->size > object_size_limit)
        return unsupported(e, "an allocation of this type");
    Optional<ConstantAddress> made;
    if (constructs) {
        made = construction_place(e, storage, whole);
        if (!made)
            return {};
    } else {
        made =
            memory.allocate(whole.stored(), static_cast<uint32_t>(layout->size),
                            *unions, e.index(), array);
        if (!made)
            return unsupported(e, "so many objects");
    }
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
    if (listed)
        object = initializer->type().as_array()->element();
    uint32_t clauses = 0;
    if (listed)
        clauses = initializer->argument_count() - 1;
    uint32_t next = 0;
    /* ([ext:gnu_zero_length_array]: an object may have no bytes) */
    bool more = layout->size || !array;
    for (uint64_t at = 0; more;) {
        if (++steps > step_limit)
            return out_of_steps();
        uint32_t temporaries = memory.top();
        Expression given = *initializer;
        if (listed)
            given = initializer->argument(std::min(next++, clauses));
        Type type = object;
        /* [dcl.init.string]: several elements at once */
        if (initializes_elements(given, object))
            type = given.type();
        uint64_t size = context.layout(type)->size;
        if (!initialize(made->moved(static_cast<uint32_t>(at)), type, given) ||
            !end_full_expression(temporaries, e))
            return {};
        at += size;
        more = size && at < layout->size;
    }
    return value(*made);
}

/* [expr.const]: a call of a replaceable operator new or delete is constant
   evaluation's own; of another global one, an ordinary call (none) */
Optional<Evaluated> Evaluator::replaced_allocation(Expression e, Function f)
{
    if (!f.is_replaceable_allocation())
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
            return stated_in_call(e, "subexpression not valid in a constant "
                                     "expression");
        return stated_in_call(
            e, "cannot allocate untyped memory in a constant "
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
    if (element.as_function_type())
        return stated_in_call(e, "cannot allocate memory of a function type");
    if (!layout)
        return stated_in_call(e,
                              "cannot allocate memory of an incomplete type");
    if (!layout->size)
        return unsupported(e, "an allocation of this type");
    if (given.value % layout->size)
        return stated_in_call(e, "the allocated size is not a multiple of the "
                                 "size of the element type");
    if (given.value > object_size_limit)
        return stated_in_call(
            e, "cannot allocate array; evaluated array bound is too "
               "large");
    auto count = static_cast<uint32_t>(given.value / layout->size);
    Type whole = context.array_of(element, count);
    if (has_virtual_base(whole))
        return virtual_base_object(e);
    auto unions = union_objects(whole);
    if (!unions)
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
        return stated_in_call(
            e, "'std::allocator<...>::deallocate' used to delete a "
               "null pointer");
    Optional<uint32_t> place;
    if (at.base() == Base::Object) {
        place = memory.find(at.number());
        if (!place)
            return stated_in_call(e, "delete of pointer that has already been "
                                     "deleted");
    }
    if (!place || !ConstantMemory::allocated(*place))
        return stated_in_call(e, "delete of pointer that does not point to a "
                                 "heap-allocated object");
    if (!memory.allocation(*place).storage)
        return stated_in_call(
            e, "'std::allocator<...>::deallocate' used to delete "
               "pointer to object allocated with 'new'");
    if (at.offset())
        return stated_in_call(e, "delete of pointer to subobject");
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
                context.unqualified(
                    context.bound_type(memory[*place].block.type)
                        .as_array()
                        ->element()) == context.unqualified(wanted))
                return operand;
    return violated(Violation::CastFromVoid, e);
}

/* [class.free]: whether `c` or a base class of it declares a deallocation
   function */
static bool has_deallocation(Class c)
{
    bool found = false;
    for (Declaration d : c.members())
        if (auto f = d.as_function())
            found = found || f->name().is_deallocation();
    for (BaseClass base : c.bases())
        found = found || has_deallocation(base.base);
    return found;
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
        return stated_in_call(
            e, "'delete' used to delete pointer to object allocated "
               "with 'std::allocator<...>::allocate'");
    if (allocation.destroyed)
        return stated(e, "destruction of object outside its lifetime is not "
                         "allowed in a constant expression");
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
    bool exact = context.unqualified(object) == context.unqualified(pointee);
    /* [expr.delete]/3 */
    if (!exact) {
        auto c = pointee.as_class();
        if (form.array || !c || !form.virtual_)
            return stated(e, "delete of object through pointer to a "
                             "different type");
    } else if (at.offset() != 0) {
        return stated(e, "delete of pointer to subobject");
    }
    bool replaceable = form.replaceable;
    /* /3: the deallocation function is the dynamic type's */
    if (form.virtual_ && !form.global)
        if (auto c = object.as_class())
            replaceable = !has_deallocation(*c);
    if (!replaceable)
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
    if (!ready(at, e, ObjectAccess::Destruction) ||
        !in_active_member(e.operand(), at, ObjectAccess::Destruction) ||
        !modifiable(e, at))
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
    if (!active(*in, at, type)) {
        (void)inactive(e.operand(), *in, at);
        failure.access = ObjectAccess::Destruction;
        return {};
    }
    if (!destroy(at, type, e))
        return {};
    /* (a destructor's calls may have moved the objects) */
    uint32_t place = *memory.find(at.number());
    /* (a base class's tail padding may hold a member of the class) */
    uint32_t own = own_size(context, type);
    memset(memory.view(place).mask + at.offset(), 0, own);
    Optional<uint32_t> element = memory.element_of(place, at.offset());
    if (element && layout->size == memory.allocation(place).stride)
        memory.lifetime(place, *element) = 0;
    else
        memory.end_part(at.number(), at.offset(), own, class_index(type));
    /* (a whole object's, not a member's at its start) */
    Type held = context.bound_type(memory[place].block.type);
    if (!at.offset() && !held.as_array() &&
        context.unqualified(held) == context.unqualified(type)) {
        memory[place].destroyed = false;
        /* (storage of its own stays, for a delete-expression to end) */
        if (ConstantMemory::allocated(place))
            memory.allocation(place).destroyed = true;
        else
            memory.end(place);
    }
    return value(0);
}

/* ... of a pointer the question has no answer for; the library's function is
   what its caller called */
Evaluated Evaluator::no_lifetime(Expression call, LifetimeQuestion why)
{
    struct Refused {
        const char *builtin;
        const char *library;
    };
    static constexpr auto refused = std::to_array<Refused>({
        {.builtin = "'__builtin_is_within_lifetime' cannot be called with a "
                    "null pointer",
         .library = "'std::is_within_lifetime' cannot be called with a null "
                    "pointer"},
        {.builtin = "'__builtin_is_within_lifetime' cannot be called with a "
                    "one-past-the-end pointer",
         .library = "'std::is_within_lifetime' cannot be called with a "
                    "one-past-the-end pointer"},
        {.builtin = "'__builtin_is_within_lifetime' cannot be called with a "
                    "pointer to an object whose lifetime has not yet begun",
         .library = "'std::is_within_lifetime' cannot be called with a "
                    "pointer to an object whose lifetime has not yet begun"},
    });
    const Refused &message = refused[static_cast<size_t>(why)];
    if (!frame.function || !of_std(*frame.function))
        return stated(call, message.builtin);
    (void)stated(call, message.library);
    if (frame.call)
        return noted_at(frame.call->where());
    return {};
}

/* P2641R4 [meta.const.eval], [impl.clang]: whether the object the argument
   points to is within its lifetime.  "Pointers that are ... null or past
   the end", or to what this evaluation initializes, have no answer */
Evaluated Evaluator::within_lifetime(Expression call)
{
    Expression argument = *call.arguments().begin();
    Evaluated given = prvalue(argument);
    if (!given)
        return given;
    ConstantAddress at = given.address();
    if (at.is_null())
        return no_lifetime(call, LifetimeQuestion::Null);
    if (at.is_past_end())
        return no_lifetime(call, LifetimeQuestion::PastEnd);
    Type type = argument.without_conversions().type();
    if (auto pointer = type.as_pointer())
        type = pointer->pointee();
    else if (auto array = type.as_array())
        type = array->element();
    type = context.unqualified(type);
    auto layout = context.layout(type);
    uint32_t size = 0;
    if (layout && !type.is_void())
        size = static_cast<uint32_t>(layout->size);
    ConstantView in;
    switch (at.base()) {
    case Base::Object: {
        if ((initializing && initializing->object.number() == at.number()) ||
            result_object == Optional<uint32_t>(at.number()))
            return no_lifetime(call, LifetimeQuestion::NotBegun);
        auto place = memory.find(at.number());
        /* (destroyed, its storage still there) */
        if (!place && memory.type_ended(at.number()))
            return value(0);
        if (!place) {
            (void)violated(Violation::OutsideLifetime, call);
            return {};
        }
        if (!alive(at) || memory.part_ended(at.number(), at.offset(), size))
            return value(0);
        in = memory.view(*place);
        break;
    }
    case Base::Variable: {
        Variable variable =
            *context.declaration(at.declaration()).as_variable();
        if (variable.constant_state() == ConstantState::Evaluating)
            return no_lifetime(call, LifetimeQuestion::NotBegun);
        Evaluated known = variable_value(call, variable);
        if (!known)
            return known;
        if (!variable.type().element_type().as_class())
            return value(1);
        if (size && reads_mutable(context, variable.type(), at.offset(), type))
            return mutable_read(call);
        in = memory.kept(static_cast<uint32_t>(known.value));
        break;
    }
    case Base::Temporary:
        in = memory.kept(at.number());
        if (!context.bound_type(in.type).is_const())
            return stated(call, "read of temporary is not allowed in a "
                                "constant expression outside the expression "
                                "that created the temporary");
        break;
    default:
        return stated(call, "read of object whose value is not known");
    }
    if (!in.unions || !size)
        return value(1);
    return value(static_cast<uint64_t>(active(in, at, type)));
}

} // namespace cplusplus::sema2

} // extern "C++"
