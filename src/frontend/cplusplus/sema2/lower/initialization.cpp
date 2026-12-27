/*
 * initialization.cpp: [dcl.init] objects initialized and destroyed by the
 * code of a function: of any type, arrays element by element, and the
 * temporaries whose lifetime a reference extends ([class.temporary]/6).
 * Ported from vir-build's initialize.cpp and cleanup.cpp.
 */
#include "../context/evaluation/subobject.h"
#include "../model/subobject-initializers.h"
#include "lowering.h"
#include "vectors.h"
#include "../model/class.h"
#include "../context/restore.h"
#include "../context/exception-specification.h"
#include <algorithm>
#include <ranges>

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Scalar;
using codegen::gen::Value;

bool Lowering::trivially_destructible(Type type)
{
    /* [ext:gnu_zero_length_array]: no element to destroy */
    if (type.has_no_elements())
        return true;
    auto c = type.element_type().as_class();
    if (!c || !c->has_nontrivial_destructor())
        return true;
    /* [impl.clang]: a constexpr destructor with an empty body, of a class
       with no base and no member that is destroyed, is no code: neither a
       function, nor a call, nor a registration */
    auto declared = c->destructor();
    if (!declared || declared->constexpr_kind() != ConstexprKind::Constexpr ||
        declared->is_virtual() || !declared->body())
        return false;
    if (!c->bases().empty() || !declared->body()->statements().empty())
        return false;
    bool trivial = true;
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (member && !trivially_destructible(member->type())) {
            trivial = false;
            break;
        }
    }
    return trivial;
}

/* the initializer leaves nothing but zero bytes: elements it repeats are
   filled at once */
bool Lowering::is_zero_initializer(Expression e) const
{
    /* [abi:data-member-pointers]: a null pointer to data member is no zero */
    OwnedArray<uint64_t> nulls;
    if (e.type().as_member_pointer())
        null_data_members(e.type(), 0, nulls);
    if (!nulls.empty())
        return false;
    switch (e.kind()) {
    case ExpressionKind::Literal:
        return e.value() == ConstantValue{};
    case ExpressionKind::Conversion:
        return e.conversion() == ConversionKind::NullPointer &&
               e.operand().kind() == ExpressionKind::Literal;
    case ExpressionKind::ValueInitialize:
        return zero_initializes(e.type());
    case ExpressionKind::Aggregate:
        for (Expression element : e.arguments())
            if (!is_zero_initializer(element))
                return false;
        return true;
    default:
        return false;
    }
}

Value Lowering::element_address(Value at, uint64_t offset, FunctionBuilder &b)
{
    if (!offset)
        return at;
    return b.offset(at, static_cast<int64_t>(offset));
}

/* a loop over the elements `first` to `count` of the array at `at`, each
   of `size` bytes, in reverse order when `reverse`: the caller builds the
   body on `element`, then ends it */
Lowering::ElementLoop Lowering::begin_elements(Value at, uint64_t first,
                                               uint64_t count, uint64_t size,
                                               bool reverse, FunctionBuilder &b)
{
    return begin_element_bytes(
        at, b.integer(vir::Type::I64, static_cast<int64_t>(first * size)),
        b.integer(vir::Type::I64, static_cast<int64_t>(count * size)), size,
        reverse, b);
}

/* ... of the bytes from `first` to `end` */
Lowering::ElementLoop Lowering::begin_element_bytes(Value at, Value first,
                                                    Value end, uint64_t size,
                                                    bool reverse,
                                                    FunctionBuilder &b)
{
    ElementLoop loop{
        .offset = {.address = b.slot(8, 8), .scalar = Scalar::I64, .align = 8},
        .test = b.label(),
        .end = b.label(),
        .size = size,
        .reverse = reverse};
    Value start = first;
    Value stop = end;
    if (reverse) {
        start = end;
        stop = first;
    }
    b.store(loop.offset, start);
    b.place(loop.test);
    Value offset = b.load(loop.offset);
    BlockLabel body = b.label();
    b.branch_if(b.compare(Compare::Ne, offset, stop, false), body, loop.end);
    b.place(body);
    if (reverse) {
        offset = b.binary(Binary::Sub, offset,
                          b.integer(vir::Type::I64, static_cast<int64_t>(size)),
                          false, false);
        b.store(loop.offset, offset);
    }
    loop.element = b.offset(at, offset);
    loop.position = offset;
    return loop;
}

void Lowering::end_elements(const ElementLoop &loop, FunctionBuilder &b)
{
    if (!loop.reverse) {
        Value next =
            b.binary(Binary::Add, b.load(loop.offset),
                     b.integer(vir::Type::I64, static_cast<int64_t>(loop.size)),
                     false, false);
        b.store(loop.offset, next);
    }
    if (!b.is_terminated())
        b.branch(loop.test);
    b.place(loop.end);
}

/* [dcl.init]/17: the object of type `type` at `at` from `initializer`, a
   value of the type or the glvalue a reference is bound to; `extended`:
   a temporary bound to a reference in it lives as long as the object */
void Lowering::initialize(Type type, Expression initializer, Value at,
                          bool extended, FunctionBuilder &b, uint32_t alignment,
                          bool overlapping)
{
    /* [expr.prim.lambda.capture]/15: an array captured by copy, its elements
       trivially copyable (LambdaRules::by_copy) */
    if (type.as_array() && !initializer.is_prvalue() &&
        initializer.kind() != ExpressionKind::StringLiteral) {
        ObjectLayout layout = *context.layout(type);
        b.copy(at, layout.alignment, address(initializer, b), layout.alignment,
               layout.size);
        return;
    }
    /* [intro.execution]/7: a volatile vector is written by volatile
       accesses, from an object made first */
    if (type.is_volatile() && type.as_vector()) {
        ObjectLayout layout = *context.layout(type);
        Value made = temporary(type, b);
        initialize_object(initializer, made, extended, b);
        VectorLowering(*this, b).volatile_copy(at, layout.alignment, made,
                                               layout.alignment, layout.size);
        return;
    }
    if (held_in_memory(type) || type.as_array()) {
        initialize_object(initializer, at, extended, b, none_value,
                          overlapping);
        return;
    }
    Optional<Scalar> scalar = scalar_of(type);
    if (!scalar) {
        refuse(initializer.where(), "dcl.init",
               "lowering the initialization of an object of this type");
        return;
    }
    Value value;
    if (extended && initializer.kind() == ExpressionKind::Conversion &&
        initializer.conversion() == ConversionKind::BackingArray)
        value = materialize(initializer.operand(), true, b);
    else if (!type.as_reference())
        value = expression(initializer, b);
    else if (extended)
        value = extended_address(initializer, b);
    else
        value = address(initializer, b);
    b.store({.address = at,
             .scalar = *scalar,
             .align = std::min(alignment, scalar_bytes(*scalar)),
             .is_volatile = type.is_volatile()},
            value);
}

/* [class.temporary]/6: "The temporary object to which the reference is
   bound or the temporary object that is the complete object of a
   subobject to which the reference is bound persists for the lifetime of
   the reference if the glvalue to which the reference is bound was
   obtained through one of the following": a temporary materialization
   conversion, a member or an array element of one, by name, subscript or .*,
   a conversion to a base, a comma's right operand, a conditional's operands */
Value Lowering::extended_address(Expression e, FunctionBuilder &b)
{
    if (common && common->operand == e)
        return common->value;
    switch (e.kind()) {
    case ExpressionKind::Materialize:
        return materialize(e, true, b);
    case ExpressionKind::Conversion:
        if (e.is_moved())
            break;
        /* (/6.6: a cast to a reference, of the same address) */
        if (e.conversion() == ConversionKind::Identity ||
            e.conversion() == ConversionKind::Qualification)
            return extended_address(e.operand(), b);
        if (e.conversion() == ConversionKind::DerivedToDirectBase)
            return direct_base_address(extended_address(e.operand(), b),
                                       *e.operand().type().as_class(),
                                       *e.type().as_class(), b);
        if (e.conversion() != ConversionKind::DerivedToBase)
            break;
        return base_address(extended_address(e.operand(), b),
                            *e.operand().type().as_class(),
                            *e.type().as_class(), b);
    case ExpressionKind::Member:
        if (e.accessed_member().type().as_reference())
            break;
        return element_address(extended_address(e.object(), b),
                               e.accessed_member().offset(), b);
    /* (/6.3, /6.5: a subscript whose operand is an array, a .* expression) */
    case ExpressionKind::Indirection:
        if (auto array = e.subscripted_array())
            return extended_part(e, *array, b);
        break;
    case ExpressionKind::MemberPointerAccess:
        return extended_part(e, e.left(), b);
    case ExpressionKind::Comma:
        discarded(e.left(), b);
        return extended_address(e.right(), b);
    case ExpressionKind::Await:
        return extended_address(await(e, b), b);
    case ExpressionKind::Conditional:
        if (e.is_lvalue())
            break;
        return extended_conditional(e, b);
    default:
        break;
    }
    return address(e, b);
}

/* ... of a subobject `e` of the glvalue `whole`, its operand, evaluated
   where it stands among the others */
Value Lowering::extended_part(Expression e, Expression whole,
                              FunctionBuilder &b)
{
    Restore<Optional<Expression>> restore(extending, whole);
    return address(e, b);
}

/* ... of an xvalue conditional, the temporary of the operand taken: each
   arm's address, its temporaries flagged */
Value Lowering::extended_conditional(Expression e, FunctionBuilder &b)
{
    Restore<Optional<CommonState>> restore(common, common);
    share_common(e, b);
    if (auto chosen = chosen_operand(e))
        return extended_address(*chosen, b);
    codegen::gen::Place result{
        .address = b.slot(scalar_bytes(Scalar::Ptr), scalar_bytes(Scalar::Ptr)),
        .scalar = Scalar::Ptr,
        .align = scalar_bytes(Scalar::Ptr)};
    ConditionalPaths paths = begin_conditional(e, b);
    for (bool first : {true, false}) {
        Expression arm = conditional_arm(e, paths, first, b);
        if (arm.type().is_void())
            discarded(arm, b);
        else
            b.store(result, extended_address(arm, b));
        end_conditional_arm(paths, first, b);
    }
    return b.load(result);
}

/* [conv.rval]/1: the temporary object a prvalue initializes; its address.
   [class.temporary]/4: destroyed at the end of the full-expression, or
   (`extended`) with the reference bound to it */
Value Lowering::materialize(Expression e, bool extended, FunctionBuilder &b)
{
    Type type = e.type();
    if (!context.layout(type)) {
        refuse(e.where(), "conv.rval", "lowering a temporary of this type");
        return b.integer(vir::Type::Ptr, 0);
    }
    if (extended && naming)
        return static_temporary(e, b);
    /* (const as it is written: not what a reference to const binds to) */
    if (e.operand().type().element_type().is_const())
        if (auto merged = merged_constant(type, e.operand()))
            return b.symbol_address(merged->reference());
    Value object = temporary(type, b);
    initialize(type, e.operand(), object, extended, b);
    if (!trivially_destructible(type))
        live.append({.of = type, .at = object, .extended = extended});
    return object;
}

/* [ext:clang_vla]: each element of the variably sized array `type` at `at`,
   from `each` (the initializer of the arrays around it) or by
   default-initialization */
void Lowering::construct_elements(Location where, Type type,
                                  Optional<Expression> each, Value at,
                                  FunctionBuilder &b)
{
    for (Type array = type; array.as_array() && each;
         array = array.as_array()->element()) {
        if (each->kind() != ExpressionKind::Aggregate ||
            each->arguments().size() != 1) {
            refuse(where, "ext:clang_vla",
                   "lowering this initialization of a variable length array");
            return;
        }
        each = *each->arguments().begin();
    }
    Type element = type.element_type();
    uint64_t size = context.layout(element)->size;
    Value bytes = object_bytes(where, type, b);
    uint32_t mark = live.size();
    Optional<Value> made = guard_elements(element, at, b);
    ElementLoop loop = begin_element_bytes(at, b.integer(vir::Type::I64, 0),
                                           bytes, size, false, b);
    if (each) {
        uint32_t temporaries = live.size();
        initialize(element, *each, loop.element, false, b);
        end_full_expression(temporaries, b);
    } else {
        default_initialize(element, loop.element, b);
    }
    elements_made(made, loop.element, size, b);
    end_elements(loop, b);
    live.resize(mark);
}

/* [dcl.init]/7: "To default-initialize an object of type T means: ... If T
   is an array type, each element is default-initialized." */
void Lowering::default_initialize(Type type, Value at, FunctionBuilder &b)
{
    if (trivially_default_constructible(type))
        return;
    if (auto c = type.as_class()) {
        default_initialize(*c, at, b);
        return;
    }
    if (type.is_variably_sized()) {
        construct_elements(type.element_type().as_class()->where(), type,
                           none_value, at, b);
        return;
    }
    ArrayType array = *type.as_array();
    /* ([ext:gnu_zero_length_array]: no element, whose class need not have a
       default constructor) */
    if (array.bound() == 0)
        return;
    uint64_t size = context.layout(array.element())->size;
    uint32_t mark = live.size();
    Optional<Value> made = guard_elements(array.element(), at, b);
    ElementLoop loop = begin_elements(at, 0, array.bound(), size, false, b);
    default_initialize(array.element(), loop.element, b);
    elements_made(made, loop.element, size, b);
    end_elements(loop, b);
    live.resize(mark);
}

/* [class.dtor]/14, [dcl.init]: an array's elements "in the reverse order of
   the completion of their constructor" */
void Lowering::destroy(Type type, Value at, FunctionBuilder &b)
{
    if (trivially_destructible(type))
        return;
    if (auto c = type.as_class()) {
        destroy(*c, at, b);
        return;
    }
    ArrayType array = *type.as_array();
    Type element = type.element_type();
    /* [ext:clang_vla]: of its elements, the bytes known at run time */
    if (type.is_variably_sized()) {
        uint64_t each = context.layout(element)->size;
        Value bytes = object_bytes(element.as_class()->where(), type, b);
        if (back_end.exceptions() && destruction_throws(*element.as_class())) {
            Value extent = b.slot(8, 8);
            b.store({.address = extent, .scalar = Scalar::Ptr, .align = 8},
                    b.offset(at, bytes));
            destroy_elements(*element.as_class(), at, extent, b);
            return;
        }
        ElementLoop loop = begin_element_bytes(at, b.integer(vir::Type::I64, 0),
                                               bytes, each, true, b);
        destroy(element, loop.element, b);
        end_elements(loop, b);
        return;
    }
    uint64_t size = context.layout(array.element())->size;
    /* [except.ctor]/3: the others are destroyed when one throws */
    if (back_end.exceptions() && destruction_throws(*element.as_class())) {
        Value extent = b.slot(8, 8);
        b.store({.address = extent, .scalar = Scalar::Ptr, .align = 8},
                element_address(at, array.bound() * size, b));
        destroy_elements(*element.as_class(), at, extent, b);
        return;
    }
    ElementLoop loop = begin_elements(at, 0, array.bound(), size, true, b);
    destroy(array.element(), loop.element, b);
    end_elements(loop, b);
}

/* [except.ctor]/3: "If the initialization ... of an object ... is
   terminated by an exception, the destructor is invoked for each of the
   object's direct subobjects ... whose initialization has completed": of the
   array at `at`, the elements up to the address in the slot returned (none
   where nothing would be destroyed) */
Optional<Value> Lowering::guard_elements(Type element, Value at,
                                         FunctionBuilder &b)
{
    if (!guards_parts() || trivially_destructible(element))
        return none_value;
    element = element.element_type();
    Value extent = b.slot(8, 8);
    b.store({.address = extent, .scalar = Scalar::Ptr, .align = 8}, at);
    live.append({.of = element,
                 .at = at,
                 .kind = LiveObject::Kind::Elements,
                 .unwinding_only = true,
                 .extent = extent});
    return extent;
}

/* ... the one at `element`, of `size` bytes, is made */
void Lowering::elements_made(Optional<Value> extent, Value element,
                             uint64_t size, FunctionBuilder &b)
{
    if (extent && !b.is_terminated())
        b.store({.address = *extent, .scalar = Scalar::Ptr, .align = 8},
                b.offset(element, static_cast<int64_t>(size)));
}

static bool holds_reference(Type type)
{
    type = type.element_type();
    if (type.as_reference())
        return true;
    auto c = type.as_class();
    if (!c)
        return false;
    for (BaseClass base : c->bases())
        if (holds_reference(Type::of_class(base.base)))
            return true;
    bool found = false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            found = found || holds_reference(member->type());
    return found;
}

/* ... the element at `offset` of its array */
void Lowering::initialize_element(Type type, Expression initializer, Value at,
                                  uint64_t offset, bool extended,
                                  FunctionBuilder &b)
{
    element_positions.append(
        b.integer(vir::Type::I64, static_cast<int64_t>(offset)));
    initialize(type, initializer, at, extended, b);
    element_positions.resize(element_positions.size() - 1);
}

void Lowering::elementwise(Expression e, FunctionBuilder &b)
{
    ArrayType array = *e.left().type().as_array();
    uint64_t size = context.layout(array.element())->size;
    ElementLoop loop =
        begin_elements(address(e.left(), b), 0, array.bound(), size, false, b);
    element_positions.append(loop.position);
    uint32_t mark = live.size();
    discarded(e.right(), b);
    end_full_expression(mark, b);
    element_positions.resize(element_positions.size() - 1);
    end_elements(loop, b);
}

/* [dcl.init.aggr]/3, /5: an array's elements in order, the last
   initializer for every element from its place on */
void Lowering::initialize_array(Expression aggregate, Value at, bool extended,
                                FunctionBuilder &b)
{
    extended = extended && !aggregate.from_parentheses();
    bool constructs = constructing_from && *constructing_from == aggregate &&
                      !aggregate.from_parentheses();
    ArrayType array = *aggregate.type().as_array();
    Type element = array.element();
    auto layout = context.layout(element);
    if (!layout) {
        refuse(aggregate.where(), "dcl.init.aggr",
               "lowering an array of this type");
        return;
    }
    uint64_t bound = array.bound();
    uint32_t given = aggregate.argument_count();
    uint32_t guard = live.size();
    Optional<Value> made = guard_elements(element, at, b);
    for (uint32_t i = 0; i < given; i++) {
        Expression initializer = aggregate.argument(i);
        uint64_t rest = bound - i;
        if (failed)
            return;
        if (i + 1 < given || rest <= 1) {
            if (rest) {
                Value place = element_address(at, i * layout->size, b);
                Restore<Optional<Expression>> outer_list(constructing_from);
                if (constructs)
                    constructing_from = initializer;
                initialize_element(element, initializer, place,
                                   i * layout->size, extended, b);
                elements_made(made, place, layout->size, b);
            }
            continue;
        }
        if (is_zero_initializer(initializer)) {
            b.fill(element_address(at, i * layout->size, b), layout->alignment,
                   0, rest * layout->size);
            continue;
        }
        /* (each element's references need temporaries of their own) */
        if (extended && holds_reference(element)) {
            for (uint64_t k = i; k < bound && !failed; k++) {
                Value place = element_address(at, k * layout->size, b);
                initialize_element(element, initializer, place,
                                   k * layout->size, true, b);
                elements_made(made, place, layout->size, b);
            }
            continue;
        }
        ElementLoop loop = begin_elements(at, i, bound, layout->size, false, b);
        uint32_t mark = live.size();
        element_positions.append(loop.position);
        initialize(element, initializer, loop.element, false, b);
        element_positions.resize(element_positions.size() - 1);
        /* [class.temporary]/5: "the destruction of every temporary created
           in a default argument is sequenced before the construction of
           the next array element, if any" */
        end_full_expression(mark, b);
        elements_made(made, loop.element, layout->size, b);
        end_elements(loop, b);
    }
    /* (the array is the one to destroy now) */
    if (made)
        retire(guard);
}

/* [dcl.init.string]/1, /3: the literal's elements, then zeros;
   [class.copy.ctor]/14.1: an array member copied (of trivial copies: the
   analysis refuses others) */
void Lowering::copy_array(Expression copy, Value at, FunctionBuilder &b)
{
    ObjectLayout to = *context.layout(copy.type());
    ObjectLayout from = *context.layout(copy.operand().type());
    uint64_t copied = std::min(from.size, to.size);
    Value source = address(copy.operand(), b);
    b.copy(at, to.alignment, source, from.alignment, copied);
    if (copied < to.size)
        b.fill(element_address(at, copied, b), from.alignment, 0,
               to.size - copied);
}

/* [class.temporary]/4 of an operand evaluated on one path only: the
   temporaries `arm` made since `mark` get a flag that says whether they
   were made; true when there are any */
bool Lowering::flag_conditional_temporaries(uint32_t mark, FunctionBuilder &b)
{
    uint32_t made = live.size();
    OwnedArray<uint32_t> flagged;
    for (uint32_t i = mark; i < made; i++) {
        /* (a landing pad before knows it was made) */
        live[i].node = 0;
        if (live[i].flag || live[i].kind == LiveObject::Kind::Done)
            continue;
        Value flag = b.slot(1, 1);
        /* (the arm may end in a throw-expression) */
        if (!b.is_terminated())
            b.store({.address = flag, .scalar = Scalar::Bool, .align = 1},
                    b.integer(vir::Type::I32, 1));
        live[i].flag = flag;
        flagged.append(i);
    }
    /* (a goto out of the arm left before the stores above: what it had made
       is flagged on its own path) */
    if (flagged.empty() || pending_gotos.empty() ||
        pending_gotos[pending_gotos.size() - 1].mark <= mark)
        return made != mark;
    codegen::gen::Label rest = b.label();
    bool reached = !b.is_terminated();
    if (reached)
        b.branch(rest);
    for (PendingGoto &jump : std::views::reverse(pending_gotos)) {
        if (jump.mark <= mark)
            break;
        b.place(jump.at);
        for (uint32_t i : flagged)
            if (i < jump.mark)
                b.store({.address = *live[i].flag,
                         .scalar = Scalar::Bool,
                         .align = 1},
                        b.integer(vir::Type::I32, 1));
        jump.at = b.label();
        b.branch(jump.at);
    }
    if (reached)
        b.place(rest);
    return true;
}

/* ... on the other path none of them was */
void Lowering::clear_conditional_flags(uint32_t mark, uint32_t end,
                                       FunctionBuilder &b)
{
    for (uint32_t i = mark; i < end; i++)
        if (live[i].flag)
            b.store(
                {.address = *live[i].flag, .scalar = Scalar::Bool, .align = 1},
                b.integer(vir::Type::I32, 0));
}

/* [class.temporary]/4: the temporaries made since `mark` destroyed, in
   the reverse order of their construction ([class.temporary]/5), but for
   those whose lifetime a reference extends, which stay */
void Lowering::end_full_expression(uint32_t mark, FunctionBuilder &b)
{
    bool extends = false;
    for (uint32_t i = mark; i < live.size(); i++)
        extends = extends || live[i].extended;
    if (!extends) {
        end_scope(mark, b);
        return;
    }
    if (!b.is_terminated())
        for (uint32_t i = live.size(); i > mark; i--) {
            LiveObject object = live[i - 1];
            if (object.extended || object.unwinding_only)
                continue;
            Restore<Optional<uint32_t>> depth(unwinding_depth, i - 1);
            clean_up(object, b);
        }
    /* ([stmt.dcl]/2: a goto out of the initializer leads past the scope of
       the reference, so it destroys the extended ones too) */
    leave_by_gotos(mark, b);
    uint32_t kept = mark;
    for (uint32_t i = mark; i < live.size(); i++)
        if (live[i].extended) {
            live[kept] = live[i];
            /* (what was around it may be gone: another landing pad) */
            live[kept++].node = 0;
        }
    live.resize(kept);
}

/* [class.base.init]/9, /13 and [dcl.init.aggr]: a bit-field given its
   value, another member initialized in place */
void Lowering::initialize_member(DataMember member, Expression initializer,
                                 Value at, bool extended, FunctionBuilder &b)
{
    if (!member.bit_width()) {
        /* (a packed __int128's or long double's value, or an array's of
           them, is made apart and copied in) */
        Type element = member.type().element_type();
        if (is_wide(element)) {
            ObjectLayout layout = *context.layout(member.type());
            uint32_t align = alignment_in(member, layout.alignment);
            if (align < layout.alignment) {
                Value held = temporary(member.type(), b);
                initialize(member.type(), initializer, held, false, b,
                           layout.alignment, false);
                b.copy(at, align, held, layout.alignment, layout.size);
                return;
            }
        }
        if (held_in_memory(member.type()) || member.type().as_array())
            aligned_object(member);
        initialize(member.type(), initializer, at, extended, b,
                   alignment_in(member, 16), member.is_overlapping());
        return;
    }
    if (is_wide(member.type())) {
        store_wide_bit_field(member, at, wide_address(initializer, b),
                             member.type().is_volatile(), b);
        return;
    }
    store_bit_field(member, at, expression(initializer, b),
                    member.type().is_volatile(), b);
}

/* [dcl.init.aggr]/4.2: "the element is copy-initialized from the
   corresponding initializer-clause", in order: the direct bases, then the
   members */
void Lowering::initialize_aggregate(Expression aggregate, Value at,
                                    bool extended, FunctionBuilder &b)
{
    extended = extended && !aggregate.from_parentheses();
    bool constructs = constructing_from && *constructing_from == aggregate &&
                      !aggregate.from_parentheses();
    Class c = *aggregate.type().as_class();
    uint32_t from = live.size();
    AggregateElements elements(c, aggregate);
    Restore<Optional<Value>> outer(this_value);
    Optional<Value> enclosing = this_value;
    bool pointers = aggregate.lists_two_pointers();
    Value first = at;
    while (auto element = elements.next()) {
        if (failed)
            return;
        Value place = element_address(at, element->offset, b);
        /* [dcl.init.list]/5: the array's end */
        if (pointers && element->initializer == aggregate.argument(1)) {
            Type to = element->member->type().as_pointer()->pointee();
            Value begin =
                b.load({.address = first, .scalar = Scalar::Ptr, .align = 8});
            b.store({.address = place, .scalar = Scalar::Ptr, .align = 8},
                    element_address(begin,
                                    aggregate.argument(1).value().low *
                                        context.layout(to)->size,
                                    b));
            continue;
        }
        if (pointers)
            first = place;
        Restore<Optional<Expression>> outer_list(constructing_from);
        if (constructs)
            constructing_from = element->initializer;
        if (!element->member) {
            initialize_object(element->initializer, place, extended, b);
            constructed(Type::of_class(*element->declaration.as_class()),
                        place);
            continue;
        }
        /* a default member initializer's `this` is the aggregate's
           ([class.mem]/9); an element's is the enclosing function's */
        this_value = enclosing;
        if (element->by_default())
            this_value = at;
        initialize_member(
            *element->member, element->initializer, place,
            extended || (constructs && element->keeps_temporaries()), b);
        /* [except.ctor]/3: destroyed if a later element's throws */
        constructed(element->member->type(), place);
    }
    /* (the aggregate is the one to destroy now) */
    for (uint32_t k = from; k < live.size(); k++)
        if (live[k].unwinding_only)
            retire(k);
}

} // namespace cplusplus::sema2
