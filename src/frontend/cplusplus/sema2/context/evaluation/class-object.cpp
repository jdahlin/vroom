/*
 * class-object.cpp: objects made: their initialization, by aggregates,
 * copies, constructors and calls ([dcl.init]), and their destruction
 * ([class.dtor]) (evaluator.h).
 */
module;

#include <algorithm>
#include <ranges>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :model;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* [class.dtor] */
static bool may_need_destruction(Type type)
{
    auto c = innermost_element(type).as_class();
    return c && c->has_nontrivial_destructor();
}

/* the bytes of `type` that are its own: a base class subobject's tail
   padding may be another's ([abi:class-types]), and an empty object's
   byte */
uint32_t own_size(const Context &context, Type type)
{
    if (auto c = type.as_class(); c && c->is_empty())
        return 0;
    if (auto c = type.as_class())
        return static_cast<uint32_t>(c->data_size());
    if (auto layout = context.layout(type))
        return static_cast<uint32_t>(layout->size);
    return 0;
}

/* [dcl.constexpr] */
bool Evaluator::has_virtual_base(Type type)
{
    auto c = innermost_element(type).as_class();
    return c && c->has_virtual_bases();
}

/* [dcl.constexpr]/3.4: a constexpr constructor's "class shall not have any
   virtual base classes": none makes this object */
static constexpr const char *no_constexpr_constructor =
    "a class with a virtual base class has no constexpr constructor";

Evaluated Evaluator::virtual_base_object(Expression init)
{
    return stated(init, no_constexpr_constructor);
}

/* [basic.life] */
Evaluated Evaluator::make(Location at, Type type,
                          Optional<DeclarationIndex> name)
{
    uint64_t size = 0;
    uint32_t unions = 0;
    if (has_virtual_base(type)) {
        failure = {.status = EvaluationStatus::NotConstant,
                   .violation = Violation::Stated,
                   .place = at,
                   .what = no_constexpr_constructor};
        return {};
    }
    if (type.as_reference()) {
        size = context.pointer_layout().size;
    } else {
        auto layout = context.layout(type);
        auto counted = union_objects(type);
        if (!layout || !counted || layout->size > object_size_limit)
            return unsupported(at, "expr.const", "an object of this type");
        size = layout->size;
        unions = *counted;
    }
    auto made =
        memory.push(type.stored(), static_cast<uint32_t>(size), unions, name);
    if (!made)
        return unsupported(at, "expr.const", "so many objects");
    return value(*made);
}

/* [class.dtor]/14: an object whose destructor is not trivial is destroyed
   where its scope or full-expression ends */
void Evaluator::destroyed_later(ConstantAddress object, Type type)
{
    auto place = memory.find(object.number());
    if (place && may_need_destruction(type))
        memory[*place].destroyed = true;
}

/* [dcl.type.cv]/4: a const object keeps its value once it has one */
void Evaluator::seal(ConstantAddress object, Type type)
{
    if (auto place = memory.find(object.number()))
        memory[*place].read_only = type.is_const();
}

/* [dcl.init]: the object at `place`, of `type`, given `init` */
bool Evaluator::initialize(ConstantAddress place, Type type, Expression init,
                           bool extend, Optional<DataMember> bit_field)
{
    /* [impl.clang]: an _Atomic object is made as its value is */
    if (type.as_atomic()) {
        type = type.atomic_value().qualified(type.qualifiers());
        while (init.kind() == ExpressionKind::Conversion &&
               init.conversion() == ConversionKind::ToAtomic)
            init = init.operand();
    }
    if (type.as_reference()) {
        Evaluated bound = locate(init, extend);
        /* [dcl.ref]/5: "initialized to refer to a valid object or
           function" */
        if (bound && bound.address().is_past_end() && !numbers())
            return static_cast<bool>(
                stated(init, "read of dereferenced one-past-the-end pointer "
                             "is not allowed in a constant expression"));
        return bound && store(init, place, type, bound.constant());
    }
    auto c = type.as_class();
    auto array = type.as_array();
    auto vector = type.as_vector();
    if (vector) {
        bool made = false;
        bool whole = vector_lanes(place, *vector, init, made);
        if (made)
            return whole;
    }
    auto complex = type.as_complex();
    if (complex) {
        bool made = false;
        bool whole = complex_parts(place, type, init, made);
        if (made)
            return whole;
    }
    if (!c && !array && !vector && !complex) {
        /* ([dcl.init.list]/6: the array lives as long as the object) */
        Evaluated scalar;
        if (init.kind() == ExpressionKind::Conversion &&
            init.conversion() == ConversionKind::BackingArray)
            scalar = locate(init.operand(), extend);
        else
            scalar = prvalue(init);
        /* [bit.cast]/2: the bits without a value of an unsigned ordinary
           character or std::byte: the object's is indeterminate */
        if (!scalar && init.kind() == ExpressionKind::BitCast &&
            failure.violation == Violation::Uninitialized && !bit_field &&
            type.representation() == FundamentalType::UnsignedChar) {
            auto at = memory.find(place.number());
            if (place.base() != Base::Object || !at)
                return false;
            failure = {};
            memory.view(*at).mask[place.offset()] = 0;
            return true;
        }
        return scalar && store(init, place, type, scalar.constant(), bit_field);
    }
    Restore<ExtendedIn> within(extended_in);
    if (extended_in == ExtendedIn::Initializer && init.is_written_object())
        extended_in = ExtendedIn::WrittenObject;
    switch (init.kind()) {
    case ExpressionKind::Aggregate:
        if (array)
            return array_elements(place, *array, init, extend);
        return aggregate(place, *c, init, extend);
    case ExpressionKind::StringLiteral:
        if (array)
            return string_elements(place, *array, init);
        break;
    /* [class.copy.ctor]/14: a trivial copy */
    case ExpressionKind::LvalueToRvalue: {
        Expression from = init.operand();
        if (array && from.kind() == ExpressionKind::StringLiteral)
            return string_elements(place, *array, from);
        Evaluated source = locate(from);
        return source && copy(place, source.address(), type, init) &&
               (!c || fully_initialized(place, *c, init));
    }
    case ExpressionKind::Constant:
        return copy(place,
                    ConstantAddress::of_temporary(
                        static_cast<uint32_t>(init.constant().low)),
                    type, init);
    case ExpressionKind::BitCast:
        return bit_cast(place, init);
    case ExpressionKind::Construct:
        return static_cast<bool>(invoke(init, init.called(), place, {}, true));
    /* [dcl.init]/8: zero-initialized, then default-initialized */
    case ExpressionKind::ValueInitialize:
        return zero_initialize(place, type, init) &&
               default_initialize(place, type, init);
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        return static_cast<bool>(call(init, place));
    case ExpressionKind::Comma:
        return discard(init.left()) &&
               initialize(place, type, init.right(), extend);
    case ExpressionKind::StatementExpression:
        return static_cast<bool>(statement_expression(init, place));
    case ExpressionKind::Conditional: {
        Restore<Optional<Common>> restore(common, common);
        if (!share_common(init))
            return false;
        Evaluated condition = prvalue(init.condition());
        if (!condition)
            return false;
        /* (clang extends the temporaries of its operands, T{...} or not) */
        if (extended_in == ExtendedIn::Initializer)
            extended_in = ExtendedIn::Temporary;
        if (condition.value)
            return initialize(place, type, init.if_true(), extend);
        return initialize(place, type, init.if_false(), extend);
    }
    default:
        /* [expr.prim.lambda.capture]/15: an array captured by copy is, its
           elements in turn */
        if (array && !init.is_prvalue()) {
            Evaluated source = locate(init);
            return source && copy(place, source.address(), type, init);
        }
        break;
    }
    (void)unsupported(init, "this initialization of an object");
    return false;
}

/* [dcl.init.aggr]/4: each element of an aggregate from its initializer:
   the direct bases, then the members (of a union, one member from the
   first) */
bool Evaluator::aggregate(ConstantAddress place, Class c, Expression init,
                          bool extend)
{
    extend = extend && !init.from_parentheses();
    bool constructs = constructing_from && *constructing_from == init &&
                      !init.from_parentheses();
    AggregateElements elements(c, init);
    bool whole = true;
    bool pointers = init.lists_two_pointers();
    ConstantAddress first;
    while (auto element = elements.next()) {
        /* [dcl.init.list]/5: the array's end */
        if (pointers && element->initializer == init.argument(1)) {
            Type type = element->member->type();
            uint64_t bytes = init.argument(1).value().low *
                             context.layout(type.as_pointer()->pointee())->size;
            ConstantAddress end = ConstantAddress::from_value(
                memory.address_at(view(first)->bytes));
            if (bytes)
                end = end.at_offset(static_cast<uint32_t>(end.offset() + bytes),
                                    true);
            return store(init, member_place(place, *element->member), type,
                         value(end).constant());
        }
        if (pointers)
            first = member_place(place, *element->member);
        Restore<Optional<Expression>> from(constructing_from);
        if (constructs)
            constructing_from = element->initializer;
        if (!element->member) {
            ConstantAddress at =
                place.moved(static_cast<uint32_t>(element->offset));
            if (!initialize(at,
                            Type::of_class(*element->declaration.as_class()),
                            element->initializer, extend)) {
                if (!overlooked())
                    return false;
                whole = false;
            }
            continue;
        }
        if (c.key() == ClassKey::Union)
            activate(place, c, element->declaration);
        /* (a default member initializer's `this` is the aggregate's,
           [class.mem]/9) */
        Restore<ConstantAddress> outer(frame.object);
        if (element->by_default())
            frame.object = place;
        if (!initialize_member(
                place, *element->member, element->initializer,
                extend || (constructs && element->keeps_temporaries()))) {
            if (!overlooked())
                return false;
            whole = false;
        }
    }
    return whole;
}

/* [dcl.init] */
bool Evaluator::initialize_member(ConstantAddress object, DataMember member,
                                  Expression init, bool extend)
{
    ConstantAddress place = member_place(object, member);
    Optional<DataMember> bit_field;
    if (member.bit_width())
        bit_field = member;
    bool variant = member.scope().owner()->as_class()->key() == ClassKey::Union;
    if (variant)
        filling.append(object);
    bool made = initialize(place, member.type(), init, extend, bit_field);
    if (variant)
        filling.resize(filling.size() - 1);
    return made;
}

/* [dcl.init.aggr]/5: an array's elements in order, the last initializer
   every one from its place on */
bool Evaluator::array_elements(ConstantAddress place, ArrayType array,
                               Expression init, bool extend)
{
    extend = extend && !init.from_parentheses();
    bool constructs = constructing_from && *constructing_from == init &&
                      !init.from_parentheses();
    Type element = array.element();
    auto layout = context.layout(element);
    Expression::Arguments elements = init.arguments();
    /* [ext:gnu_zero_length_array] [impl.clang]: a flexible array member
       given no element is in a constant expression, one given elements not */
    if (!array.has_bound() && !array.is_variable()) {
        if (elements.empty())
            return true;
        return static_cast<bool>(
            stated(init, "initialization of a flexible array member is not "
                         "allowed in a constant expression"));
    }
    if (!layout || !array.has_bound() || elements.empty())
        return array.has_bound() && !array.bound();
    auto size = static_cast<uint32_t>(layout->size);
    uint32_t count = elements.size();
    uint32_t i = 0;
    bool whole = true;
    for (Expression given : elements) {
        if (i == array.bound())
            return whole;
        element_indexes.append(i);
        Restore<Optional<Expression>> from(constructing_from);
        if (constructs)
            constructing_from = given;
        bool made = initialize(place.moved(i * size), element, given, extend);
        element_indexes.resize(element_indexes.size() - 1);
        if (!made && !overlooked())
            return false;
        whole = whole && made;
        i++;
    }
    if (!whole)
        return false;
    Expression last = *std::ranges::prev(elements.end());
    bool constant = last.kind() == ExpressionKind::Literal;
    for (; i < array.bound(); i++) {
        ConstantAddress at = place.moved(i * size);
        /* (a constant's bytes again) */
        if (constant) {
            ConstantView in = *view(place);
            uint8_t *to = in.bytes + at.offset();
            memcpy(to, in.bytes + place.offset() + (count - 1) * size, size);
            memset(in.mask + at.offset(), 0xff, size);
            continue;
        }
        if (++steps > step_limit) {
            (void)out_of_steps();
            return false;
        }
        element_indexes.append(i);
        /* ([impl.clang]: these last too, though a constructor called at run
           time ends the temporaries with each element) */
        Restore<Optional<Expression>> from(constructing_from);
        if (constructs)
            constructing_from = last;
        bool made = initialize(at, element, last, extend);
        element_indexes.resize(element_indexes.size() - 1);
        if (!made)
            return false;
    }
    return true;
}

/* [dcl.init.string]/1: "Successive characters of the value of the
   string-literal initialize the elements of the array"; /3: "each element
   not explicitly initialized shall be zero-initialized" */
bool Evaluator::string_elements(ConstantAddress place, ArrayType array,
                                Expression literal)
{
    StringUnits units = literal.string_units();
    auto layout = context.layout(array.element());
    auto in = view(place);
    /* [ext:gnu_zero_length_array] [impl.clang] */
    if (!array.has_bound() && !array.is_variable())
        return static_cast<bool>(
            stated(literal, "initialization of a flexible array member is not "
                            "allowed in a constant expression"));
    if (!in || !layout || !array.has_bound()) {
        (void)unsupported(literal, "this initialization of an object");
        return false;
    }
    auto size = static_cast<uint32_t>(layout->size);
    uint8_t *to = in->bytes + place.offset();
    memset(to, 0, size_t{size} * array.bound());
    memset(in->mask + place.offset(), 0xff, size_t{size} * array.bound());
    context.write_units(
        units,
        static_cast<uint32_t>(std::min<uint64_t>(units.count, array.bound())),
        size, to);
    return true;
}

/* [dcl.init]/6; "the first non-static named data member" of a union is
   its active one */
bool Evaluator::zero_initialize(ConstantAddress place, Type type, Expression at)
{
    auto in = view(place);
    if (!in) {
        (void)violated(Violation::OutsideLifetime, at);
        return false;
    }
    uint32_t size = own_size(context, type);
    memset(in->bytes + place.offset(), 0, size);
    memset(in->mask + place.offset(), 0xff, size);
    uint32_t unions = union_objects(type).value_or(0);
    if (!unions)
        return true;
    FoundSubobject found;
    if (find_subobject(context, context.bound_type(in->type), place.offset(),
                       type, none_value, found, place.union_path()))
        for (uint32_t i = 0; i < unions; i++)
            in->active[found.union_ + i] = 1;
    return true;
}

/* [dcl.init]/7: by the default constructor, or each subobject
   default-initialized (a scalar is left without a value) */
bool Evaluator::default_initialize(ConstantAddress place, Type type,
                                   Expression at)
{
    if (auto array = type.as_array()) {
        auto layout = context.layout(array->element());
        auto c = innermost_element(type).as_class();
        if (!c || !layout || !array->has_bound() ||
            (c->has_trivial_default_constructor() && !c->is_polymorphic()))
            return true;
        for (uint64_t i = 0; i < array->bound(); i++) {
            if (++steps > step_limit) {
                (void)out_of_steps();
                return false;
            }
            if (!default_initialize(
                    place.moved(static_cast<uint32_t>(i * layout->size)),
                    array->element(), at))
                return false;
        }
        return true;
    }
    auto c = type.as_class();
    if (!c)
        return true;
    /* ([impl.clang]: a definition's evaluation makes no call) */
    if (defining && depth == 1 && !c->has_trivial_default_constructor())
        return static_cast<bool>(violated(Violation::None, at));
    if (!c->default_constructor_is_implicit()) {
        auto construction = c->default_construction();
        if (c->default_construction_refused())
            return static_cast<bool>(violated(Violation::None, at));
        if (!construction) {
            (void)unsupported(at, "this default-initialization");
            return false;
        }
        /* [expr.const]/13: of a consteval constructor, the value its
           immediate invocation was evaluated to */
        if (construction->kind() != ExpressionKind::Construct)
            return initialize(place, type, *construction);
        /* (its default arguments are its operands) */
        if (construction->operands().empty())
            return static_cast<bool>(
                invoke(at, construction->called(), place, {}, false));
        return static_cast<bool>(
            invoke(*construction, construction->called(), place, {}, true));
    }
    if (c->has_trivial_default_constructor() && !c->is_polymorphic())
        return true;
    Restore<ConstantAddress> self(frame.object, place);
    uint32_t mark = memory.top();
    return default_members(place, *c, none_value, at) &&
           end_kept_temporaries(mark, at);
}

/* the constructor is left: so end the temporaries made since `mark` that its
   default member initializers keep (ConstructedMember::keeps_temporaries) */
bool Evaluator::end_kept_temporaries(uint32_t mark, Expression at)
{
    for (uint32_t i = mark; i < memory.top(); i++)
        memory[i].extended = false;
    return end_full_expression(mark, at);
}

/* [class.base.init]/13: the bases, then the members, in order, each from
   its mem-initializer (of `constructor`), else its default member
   initializer, else default-initialized */
bool Evaluator::default_members(ConstantAddress place, Class c,
                                Optional<Function> constructor, Expression at)
{
    bool written = constructor && !constructor->initializers().empty();
    /* /6: a delegating constructor's target makes the whole object */
    if (written)
        if (auto target = constructor->member_initializer(c)) {
            uint32_t temporaries = memory.top();
            return initialize(place, Type::of_class(c), *target) &&
                   end_full_expression(temporaries, *target);
        }
    bool whole = true;
    for (BaseClass base : c.bases()) {
        ConstantAddress there = place.moved(static_cast<uint32_t>(base.offset));
        Type type = Type::of_class(base.base);
        Optional<Expression> initializer;
        if (written)
            initializer = constructor->member_initializer(base.base);
        uint32_t temporaries = memory.top();
        if (!initializer)
            initializer = c.base_construction_in(base.base, constructor);
        bool made = false;
        Restore<Optional<Expression>> from(constructing_from, initializer);
        if (initializer)
            made = initialize(there, type, *initializer) &&
                   end_full_expression(temporaries, *initializer);
        else
            made = default_initialize(there, type, at);
        if (!made && !overlooked())
            return false;
        whole = whole && made;
    }
    if (c.is_polymorphic())
        set_virtual_tables(place, c, c, 0);
    return initialize_members(place, c, constructor, at) && whole;
}

/* the non-static data members of `c`, those of an anonymous union or struct
   as `c`'s own ([class.union.anon]/1) */
bool Evaluator::initialize_members(ConstantAddress place, Class c,
                                   Optional<Function> constructor,
                                   Expression at)
{
    ConstructedMembers members(c, constructor);
    bool whole = true;
    while (auto found = members.next()) {
        DataMember member = found->member;
        if (found->uninstantiated) {
            (void)unsupported(at.where(), "temp.inst",
                              "a default member initializer not instantiated");
            return false;
        }
        if (c.key() == ClassKey::Union)
            activate(place, c, Declaration(member));
        ConstantAddress there =
            place.moved(static_cast<uint32_t>(member.offset()));
        /* [expr.prim.this]/3: `this` in a default member initializer is of
           the class the member is of, an anonymous one too */
        Restore<ConstantAddress> constructed(frame.object);
        if (found->by_default)
            frame.object = place;
        /* [class.base.init]/7: "The initialization performed by each
           mem-initializer constitutes a full-expression" */
        uint32_t temporaries = memory.top();
        Restore<Optional<Beginning>> begins(
            beginning,
            Beginning{.object = place, .of = c, .member = member.index()});
        bool made = false;
        Restore<Optional<Expression>> from(constructing_from,
                                           found->initializer);
        if (found->initializer)
            made = initialize_member(place, member, *found->initializer,
                                     found->keeps_temporaries()) &&
                   end_full_expression(temporaries, *found->initializer);
        else if (found->anonymous)
            made =
                initialize_members(there, *found->anonymous, constructor, at);
        else {
            /* (its lifetime begins here: what an earlier initializer stored
               is gone) */
            if (constructor && !constructor->initializers().empty())
                memset(view(there)->mask + there.offset(), 0,
                       own_size(context, member.type()));
            made = default_initialize(there, member.type(), at);
        }
        if (!made && !overlooked())
            return false;
        whole = whole && made;
    }
    return whole;
}

/* [class.copy.ctor]/14, [class.copy.assign]/12: `to` given the value of
   `from`, of a class or an array of them: its bytes, which of them have a
   value, and its unions' active members */
bool Evaluator::copy(ConstantAddress to, ConstantAddress from, Type type,
                     Expression at)
{
    /* (nothing is read of an object without members, whatever is known of
       it, but a union's object representation) */
    if (type.as_class() && !holds_value(type) &&
        type.as_class()->key() != ClassKey::Union)
        return true;
    if (!ready(from, at))
        return false;
    Optional<ConstantView> source = view(from);
    if (from.base() == Base::Temporary && source &&
        reads_mutable(context, context.bound_type(source->type), from.offset(),
                      type)) {
        (void)mutable_read(at);
        return false;
    }
    if (from.base() == Base::Variable) {
        Variable variable =
            *context.declaration(from.declaration()).as_variable();
        Evaluated known = variable_value(at, variable);
        if (!known)
            return false;
        if (reads_mutable(context, variable.type(), from.offset(), type)) {
            (void)mutable_read(at);
            return false;
        }
        source = memory.kept(static_cast<uint32_t>(known.value));
    }
    auto target = view(to);
    if (!source || !target) {
        (void)violated(Violation::OutsideLifetime, at);
        return false;
    }
    FoundSubobject read, written;
    uint32_t unions = union_objects(type).value_or(0);
    if (source->unions &&
        (!active(*source, from, type) ||
         !find_subobject(context, context.bound_type(source->type),
                         from.offset(), type, *source->active, read))) {
        (void)inactive(at, *source, from);
        return false;
    }
    if (unions &&
        !find_subobject(context, context.bound_type(target->type), to.offset(),
                        type, none_value, written, to.union_path())) {
        (void)unsupported(at, "a copy of this object");
        return false;
    }
    uint32_t size = own_size(context, type);
    memmove(target->bytes + to.offset(), source->bytes + from.offset(), size);
    memmove(target->mask + to.offset(), source->mask + from.offset(), size);
    if (unions)
        memmove(target->active + written.union_, source->active + read.union_,
                size_t{unions} * sizeof(uint16_t));
    if (auto c = type.as_class(); c && c->is_polymorphic())
        set_virtual_tables(to, *c, *c, 0);
    return true;
}

/* [class.union] */
uint16_t Evaluator::union_position(Class c, Declaration member)
{
    uint16_t position = 0;
    for (Declaration d : c.members()) {
        if (!d.as_data_member())
            continue;
        position++;
        if (d == member)
            break;
    }
    return position;
}

/* the position of the member of the union at `union_` that is active (none: a
   place no object is at) */
Optional<uint16_t *> Evaluator::active_member(ConstantAddress union_, Class c)
{
    auto in = view(union_);
    FoundSubobject found;
    if (!in || !find_subobject(context, context.bound_type(in->type),
                               union_.offset(), Type::of_class(c), none_value,
                               found, union_.union_path()))
        return none_value;
    return in->active + found.union_;
}

/* [class.union]/2: `member` becomes the active one, and another's
   lifetime ends */
void Evaluator::activate(ConstantAddress union_, Class c, Declaration member)
{
    uint16_t position = union_position(c, member);
    auto now = active_member(union_, c);
    if (!now || **now == position)
        return;
    uint16_t *member_of = *now;
    auto in = view(union_);
    /* (zeros, as padding is: static data has the bytes as they are) */
    uint32_t size = own_size(context, Type::of_class(c));
    memset(in->bytes + union_.offset(), 0, size);
    memset(in->mask + union_.offset(), 0, size);
    memset(member_of, 0, size_t{c.union_objects()} * sizeof(uint16_t));
    *member_of = position;
}

/* [class.cdtor]/4: while `most_derived` is constructed or destroyed, and
   after, it is the dynamic type of each of its base class subobjects */
void Evaluator::set_virtual_tables(ConstantAddress place, Class c,
                                   Class most_derived, uint32_t offset)
{
    if (!c.is_polymorphic())
        return;
    if (!c.primary_base()) {
        auto in = view(place);
        if (!in)
            return;
        uint64_t table =
            ConstantAddress::of_virtual_table(most_derived.index(), offset)
                .value();
        memory.hold_address(in->bytes + place.offset(), table);
        memset(in->mask + place.offset(), 0xff, memory.address_bytes());
    }
    for (BaseClass base : c.bases()) {
        auto by = static_cast<uint32_t>(base.offset);
        set_virtual_tables(place.moved(by), base.base, most_derived,
                           offset + by);
    }
}

/* [class.dtor]/9: the destructor's body, then the members and bases in
   the reverse order of their construction; an array's elements in reverse
   ([class.dtor]/14) */
bool Evaluator::destroy(ConstantAddress place, Type type, Expression at)
{
    if (!may_need_destruction(type))
        return true;
    if (auto array = type.as_array()) {
        auto layout = context.layout(array->element());
        for (uint64_t i = array->bound(); layout && i-- > 0;) {
            if (++steps > step_limit) {
                (void)out_of_steps();
                return false;
            }
            if (!destroy(place.moved(static_cast<uint32_t>(i * layout->size)),
                         array->element(), at))
                return false;
        }
        return true;
    }
    Class c = *type.as_class();
    set_virtual_tables(place, c, c, 0);
    if (auto destructor = c.provided_destructor())
        if (!invoke(at, *destructor, place, {}, false))
            return false;
    /* [class.dtor]/9: "A destructor is not invoked for a variant member" */
    if (c.key() == ClassKey::Union)
        return true;
    ScratchFrame<DataMember> members(context.scratch);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member();
            member && may_need_destruction(member->type()))
            members.append(*member);
    for (uint32_t i = members.size(); i-- > 0;)
        if (!destroy(place.moved(static_cast<uint32_t>(members[i].offset())),
                     members[i].type(), at))
            return false;
    BaseList bases = c.bases();
    for (auto at_base = bases.end(); !(at_base == bases.begin());) {
        BaseClass base = *--at_base;
        if (!destroy(place.moved(static_cast<uint32_t>(base.offset)),
                     Type::of_class(base.base), at))
            return false;
    }
    return true;
}

/* [class.temporary]/4: "Temporary objects are destroyed as the last step
   in evaluating the full-expression"; the ones whose lifetime a reference
   extends stay on the stack */
bool Evaluator::end_full_expression(uint32_t mark, Expression at)
{
    if (memory.top() == mark) [[likely]]
        return true;
    if (!end_temporaries({.first = mark, .end = memory.top()}, at))
        return false;
    bool extended = false;
    for (uint32_t i = mark; i < memory.top(); i++)
        extended = extended || memory[i].extended;
    if (!extended)
        memory.truncate(mark);
    return true;
}

bool Evaluator::end_temporaries(TemporaryRange range, Expression at)
{
    for (uint32_t i = range.end; i-- > range.first;) {
        if (memory[i].extended)
            continue;
        if (memory[i].destroyed) {
            memory[i].destroyed = false;
            memory[i].read_only = false;
            if (!destroy(memory.address(i),
                         context.bound_type(memory[i].block.type), at))
                return false;
        }
        memory.end(i);
    }
    return true;
}

/* whether a part of the object of `type` at `offset` that is destroyed with
   it has been: an element of an array, a subobject of a class whose
   destructor is not trivial */
bool Evaluator::part_destroyed(uint32_t object, Type type,
                               uint32_t offset) const
{
    if (auto array = type.as_array()) {
        auto layout = context.layout(array->element());
        for (uint64_t i = 0; layout && i < array->bound(); i++)
            if (part_destroyed(object, array->element(),
                               offset +
                                   static_cast<uint32_t>(i * layout->size)))
                return true;
        return false;
    }
    auto c = type.as_class();
    auto layout = context.layout(type);
    if (layout &&
        memory.subobject_ended(object, offset, own_size(context, type),
                               class_index(type)))
        return true;
    if (!c || !may_need_destruction(type) || c->key() == ClassKey::Union)
        return false;
    bool ended = false;
    for (BaseClass base : c->bases())
        ended = ended ||
                part_destroyed(object, Type::of_class(base.base),
                               offset + static_cast<uint32_t>(base.offset));
    for (Declaration d : c->members())
        if (auto member = d.as_data_member(); member && !member->bit_width())
            ended = ended || part_destroyed(object, member->type(),
                                            offset + static_cast<uint32_t>(
                                                         member->offset()));
    return ended;
}

/* [basic.life]/9: "If a program ends the lifetime of an object of type T with
   static ..., thread ..., or automatic ... storage duration and if T has a
   non-trivial destructor, and another object of the original type does not
   occupy that same storage location when the implicit destructor call takes
   place, the behavior of the program is undefined" ([impl.clang]: whatever
   T is) */
bool Evaluator::still_there(uint32_t place)
{
    const ConstantMemory::Object &object = memory[place];
    auto name = memory.named_by(place);
    if (!name || object.temporary || object.alias)
        return true;
    Type type = context.bound_type(object.block.type);
    /* ([impl.clang]: a definition's evaluation knows no destructor's object,
       and ends with the first statement that has no value) */
    if (defining && depth == 1 &&
        (overlooked_count || may_need_destruction(type)))
        return true;
    if (memory.find(object.serial) &&
        (!memory.any_part_ended() || !part_destroyed(object.serial, type, 0)))
        return true;
    auto variable = context.declaration(*name).as_variable();
    if (!variable)
        return true;
    failure = {.status = EvaluationStatus::NotConstant,
               .violation = Violation::DestroyedBefore,
               .at = frame.call,
               .place = variable->where(),
               .variable = variable};
    return false;
}

/* [stmt.jump]/2: the objects a scope declared end with it, in reverse */
Evaluator::Flow Evaluator::leave(uint32_t mark, Flow flow)
{
    for (uint32_t i = memory.top(); flow.jump != Jump::Failed && i-- > mark;) {
        if (!still_there(i)) {
            flow = failed();
            break;
        }
        if (!memory[i].destroyed)
            continue;
        memory[i].destroyed = false;
        memory[i].read_only = false;
        if (!frame.call && !frame.function) {
            /* (a statement expression's variable, folded) */
            failure = {.status = EvaluationStatus::NotConstant};
            flow = failed();
        } else if (!frame.call) {
            /* (a definition's own evaluation claims no more) */
            (void)unsupported(frame.function->where(), "expr.const",
                              "a destructor's call outside a call");
            flow = failed();
        } else if (!destroy(memory.address(i),
                            context.bound_type(memory[i].block.type),
                            *frame.call))
            flow = failed();
    }
    memory.truncate(mark);
    return flow;
}

} // namespace cplusplus::sema2

} // extern "C++"
