/*
 * objects.cpp: objects of class type in the lowering (doc/PLAN-sema2.md,
 * "Lowering"): their frame objects, their initialization by a copy or a
 * call, and how they are passed and returned ([abi:calls]: the target's
 * classification of their scalars, codegen::gen::classify).  Ported from
 * vir-build's fields_of and argument passing (layout.cpp, calls.cpp,
 * function-body.cpp).
 */
#include "lowering.h"
#include "vectors.h"
#include "../model/class.h"
#include "complex.h"

#include <algorithm>

namespace cplusplus::sema2
{

using codegen::gen::Field;
using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* the member a class of one non-static data member as large as itself is
   passed as, through nested ones; else the type */
Type Lowering::sole_member(Type type) const
{
    auto c = type.as_class();
    if (!c || !c->bases().empty())
        return type;
    Type only = type;
    uint32_t members = 0;
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (member->bit_width())
            return type;
        only = member->type();
        members++;
    }
    if (members != 1)
        return type;
    auto inner = context.layout(only);
    auto whole = context.layout(type);
    if (!inner || !whole || inner->size != whole->size ||
        inner->alignment != whole->alignment)
        return type;
    return sole_member(only);
}

/* [abi:calls]: the scalars an object of `type` at offset `base` is made of,
   in order of their offsets: of a class, its data members' ([abi:class-
   types] offsets), of an array, each element's; false for one holding a
   scalar the lowering has none for */
bool Lowering::fields_of(Type type, uint64_t base, OwnedArray<Field> &out) const
{
    if (auto scalar = scalar_of(type)) {
        out.append({.offset = base, .scalar = *scalar});
        return true;
    }
    WideKind kind = wide_kind(type);
    /* [abi:calls] SysV's SSE class, AAPCS64's homogeneous aggregates */
    if (is_half(kind)) {
        out.append({.offset = base, .scalar = Scalar::U16, .half = true});
        return true;
    }
    if (kind == WideKind::X87) {
        out.append({.offset = base, .scalar = Scalar::I64, .x87 = true});
        return true;
    }
    if (kind == WideKind::Binary128) {
        out.append({.offset = base, .scalar = Scalar::F64, .vector = 16});
        return true;
    }
    /* (two words) */
    if (kind != WideKind::None) {
        out.append({.offset = base, .scalar = Scalar::I64});
        out.append({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    /* [ext:gnu_complex]: the real part, then the imaginary */
    if (auto complex = type.as_complex()) {
        Type part = complex->part();
        return fields_of(part, base, out) &&
               fields_of(part, base + context.layout(part)->size, out);
    }
    /* [abi:member-pointers]: {ptr, adj} */
    if (points_to_member_function(type) && held_in_memory(type)) {
        out.append({.offset = base, .scalar = Scalar::I64});
        out.append({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    /* [ext:gnu_vector_size]: a whole register ([abi:calls]) */
    if (auto vector = type.as_vector()) {
        auto layout = context.layout(type);
        bool wide = back_end.target() == vir::Target::X8664linux && layout &&
                    (layout->size == 32 || layout->size == 64);
        bool words = vector->element().is_int128();
        /* (a class holding one is passed on arm64 by clang's rules for
           i128, which are none of the AAPCS64's: not yet) */
        if (words && back_end.target() != vir::Target::X8664linux)
            return false;
        /* (a larger one of __int128 puts its class in memory, as x87's long
           double does) */
        if (layout && words && layout->size > 16) {
            out.append({.offset = base, .scalar = Scalar::I64, .x87 = true});
            return true;
        }
        if (!layout || is_bool_vector(*vector) ||
            (!scalar_of(vector->element()) && !words &&
             !is_half(wide_kind(vector->element()))) ||
            (layout->size != 16 && layout->size != 8 && !wide))
            return false;
        out.append({.offset = base,
                    .scalar = Scalar::I64,
                    .vector = static_cast<uint8_t>(layout->size)});
        return true;
    }
    if (auto array = type.as_array()) {
        auto element = context.layout(array->element());
        auto whole = context.layout(type);
        if (!element || !whole)
            return false;
        for (uint64_t at = 0; at < whole->size; at += element->size)
            if (!fields_of(array->element(), base + at, out))
                return false;
        return true;
    }
    auto class_ = type.as_class();
    if (!class_)
        return false;
    for (BaseClass b : class_->bases())
        if (!fields_of(Type::of_class(b.base), base + b.offset, out))
            return false;
    for (Declaration d : class_->members()) {
        auto member = d.as_data_member();
        /* (an unnamed bit-field is ignored, as clang does) */
        if (member && member->bit_width() && member->name() == Name(0))
            continue;
        /* (the bytes that hold its bits, not its type's) */
        if (member && member->is_packed_bit_field()) {
            uint32_t bits = uint32_t{member->bit_shift()} + member->bit_width();
            for (uint32_t byte = 0; byte * 8 < bits; byte++)
                out.append({.offset = base + member->offset() + byte,
                            .scalar = Scalar::U8});
            continue;
        }
        if (member && !fields_of(member->type(), base + member->offset(), out))
            return false;
    }
    return true;
}

/* [abi:calls] a union of at most 16 bytes holding a binary128 value: one
   of nothing else travels as that value does (a homogeneous aggregate,
   SSE and SSEUP); AAPCS64 passes a mixed one in general registers; false:
   not such a union, or SysV's mixed one (not built) */
bool Lowering::quad_union(const OwnedArray<Field> &fields, uint64_t size,
                          Passing &out) const
{
    bool quads = false, others = false, overlapped = false;
    for (uint32_t i = 0; i < fields.size(); i++) {
        bool quad = fields[i].vector == 16 && fields[i].scalar == Scalar::F64;
        quads = quads || quad;
        others = others || !quad;
        overlapped =
            overlapped || (i > 0 && fields[i].offset == fields[i - 1].offset);
    }
    if (!quads || !overlapped || size > 16)
        return false;
    if (!others) {
        out = wide_passing(WideKind::Binary128, false);
        return true;
    }
    if (back_end.target() == vir::Target::X8664linux)
        return false;
    out = {.kind = Passing::Kind::Registers,
           .pieces = 2,
           .classes = {vir::VirClassInt, vir::VirClassInt},
           .offsets = {0, 8},
           .size = 16,
           .align = 16};
    return true;
}

/* [impl.clang] an _Atomic class, as clang passes it: in memory on x86-64,
   as the integers of its size on arm64 */
bool Lowering::atomic_class_passed_as(Type type, bool result, Passed &out) const
{
    auto layout = context.layout(type);
    if (!layout || back_end.windows())
        return false;
    out.aggregate = true;
    if (back_end.target() == vir::Target::X8664linux || layout->size > 16) {
        out.passing = {.kind = Passing::Kind::Memory,
                       .size = layout->size,
                       .align = layout->alignment};
        if (result)
            out.passing.kind = Passing::Kind::Result;
        return true;
    }
    uint8_t pieces = 1;
    if (layout->size > 8)
        pieces = 2;
    out.passing = {.kind = Passing::Kind::Registers,
                   .pieces = pieces,
                   .classes = {vir::VirClassInt, vir::VirClassInt},
                   .offsets = {0, 8},
                   .size = layout->size,
                   .align = layout->alignment};
    return true;
}

/* a copy assignment operator of `c` or of an object it holds is provided by
   the user, or there is none ([class.copy.assign]/7) */
static bool assigns_nontrivially(Class c)
{
    Name assignment = Name::operator_of(PreprocessingOpOrPunc::Equal);
    for (Declaration d : c.members()) {
        if (auto f = d.as_function();
            f && f->name() == assignment && f->parameters().size() == 1) {
            Type type = (*f->parameters().begin()).type;
            auto reference = type.as_reference();
            if (reference)
                type = reference->referred();
            auto of = type.as_class();
            bool copies =
                of && *of == c && (!reference || reference->is_lvalue());
            if (copies && (!f->is_defaulted() || f->is_deleted()))
                return true;
        }
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (member->type().as_reference() || member->element_type().is_const())
            return true;
        if (auto held = member->element_type().as_class();
            held && assigns_nontrivially(*held))
            return true;
    }
    bool found = false;
    for (BaseClass base : c.bases())
        found = found || assigns_nontrivially(base.base);
    return found;
}

/* [impl.clang], the Microsoft ABI: a class is returned in a register only
   if it is an aggregate as C++14 has it and copied by its bytes: no base
   class, virtual function, private or protected member, or constructor or
   assignment operator the user provided */
static bool returned_in_memory(Class c)
{
    if (!c.bases().empty() || c.is_polymorphic() ||
        (c.data_member_access() & ~static_cast<uint8_t>(MemberAccess::Public)))
        return true;
    for (Declaration d : c.members())
        if (auto f = d.as_function();
            f && f->is_constructor() && !f->is_defaulted())
            return true;
    return assigns_nontrivially(c);
}

bool Lowering::passed_as(Type type, bool result, Passed &out) const
{
    if (auto scalar = scalar_of(type)) {
        out = {.aggregate = false, .scalar = *scalar, .passing = {}};
        return true;
    }
    if (!held_in_memory(type))
        return false;
    if (is_wide(type)) {
        out.aggregate = true;
        out.passing = wide_passing(wide_kind(type), result);
        return true;
    }
    /* [abi:non-trivial-parameters]: a class non-trivial for the purposes of
       calls is passed by the address of the caller's temporary, returned in
       an object the caller provides (known: the analysis asked of each
       function's and call's types) */
    if (auto vector = type.as_vector()) {
        out.aggregate = true;
        return vector_passed_as(*vector, result, out.passing);
    }
    if (type.as_atomic())
        return atomic_class_passed_as(type, result, out);
    Optional<bool> nontrivial = false;
    if (auto c = type.as_class())
        nontrivial = c->is_nontrivial_for_calls();
    if (!nontrivial)
        return false;
    auto layout = context.layout(type);
    if (!layout)
        return false;
    out.aggregate = true;
    /* [abi:calls] SysV x86-64 3.2.3: a _Complex long double is returned in
       x87's st0 and st1 (class COMPLEX_X87), and passed in memory */
    if (auto complex = type.as_complex();
        complex && result && !back_end.windows() &&
        wide_kind(complex->part()) == WideKind::X87) {
        out.passing = {.kind = Passing::Kind::Registers,
                       .pieces = 2,
                       .classes = {vir::VirClassV128, vir::VirClassV128},
                       .offsets = {0, 16},
                       .size = layout->size,
                       .align = layout->alignment,
                       .x87 = true};
        return true;
    }
    if (result && context.microsoft_layout())
        if (auto c = type.as_class())
            nontrivial = *nontrivial || returned_in_memory(*c);
    if (*nontrivial) {
        out.by_address = !result;
        out.passing = {.kind = Passing::Kind::Memory,
                       .size = layout->size,
                       .align = layout->alignment};
        if (result)
            out.passing.kind = Passing::Kind::Result;
        return true;
    }
    /* [abi:calls] a class of one long double, __float128, _Float16 or __bf16
       alone travels as it does, but not on Windows x64 */
    if (WideKind only = wide_kind(sole_member(type));
        !back_end.windows() && (is_extended(only) || is_half(only))) {
        out.passing = wide_passing(only, result);
        return true;
    }
    /* [abi:calls] Windows x64: a class of 1, 2, 4 or 8 bytes in one
       integer register, any other by the address of a copy (a result
       through a pointer in rcx), whatever its members (ported from
       vir-build's passing_of, layout.cpp) */
    if (back_end.windows()) {
        uint64_t size = layout->size;
        if (size == 1 || size == 2 || size == 4 || size == 8) {
            out.passing = {.kind = Passing::Kind::Registers,
                           .pieces = 1,
                           .classes = {vir::VirClassInt},
                           .size = size,
                           .align = layout->alignment};
            return true;
        }
        Passing::Kind kind = Passing::Kind::Memory;
        if (result)
            kind = Passing::Kind::Result;
        out.passing = {.kind = kind, .size = size, .align = layout->alignment};
        return true;
    }
    /* (an aggregate too large for registers is in memory whatever its
       members: its fields are not expanded, an array member's elements
       each one, nor sorted) */
    if (codegen::gen::classify_by_size(back_end.target(), layout->size,
                                       layout->alignment, result, out.passing))
        return true;
    OwnedArray<Field> fields;
    if (!fields_of(type, 0, fields))
        return false;
    /* (sorted by offset, as classify wants: a union's members all start at
       its own; an insertion sort, the members are few) */
    for (uint32_t i = 1; i < fields.size(); i++)
        for (uint32_t j = i; j > 0 && fields[j - 1].offset > fields[j].offset;
             j--) {
            Field moved = fields[j];
            fields[j] = fields[j - 1];
            fields[j - 1] = moved;
        }
    /* [abi:calls] SysV x86-64 3.2.3: a class holding x87's long double and
       more is in memory */
    for (const Field &field : fields)
        if (field.x87) {
            Passing::Kind where = Passing::Kind::Memory;
            if (result)
                where = Passing::Kind::Result;
            out.passing = {.kind = where,
                           .size = layout->size,
                           .align = layout->alignment};
            return true;
        }
    if (quad_union(fields, layout->size, out.passing))
        return true;
    return codegen::gen::classify(
        back_end.target(), fields.data(), fields.size(), layout->size,
        layout->alignment, result, out.passing, vectors.bytes);
}

void Lowering::CallShape::declare(ParameterList declared)
{
    for (Parameter parameter : declared)
        parameters.append(
            {.type = parameter.type, .object_size = parameter.object_size});
}

uint32_t Lowering::piece_count(const Passed &p)
{
    if (p.aggregate && p.passing.kind == Passing::Kind::Registers)
        return p.passing.pieces;
    return 1;
}

void Lowering::AbiSignature::add(const Passed &passed, bool unnamed)
{
    uint32_t first = 0;
    if (!groups.empty()) {
        const Group &before = groups[groups.size() - 1];
        first = before.first_piece + piece_count(before.passed);
    }
    groups.append({.passed = passed, .first_piece = first});
    if (passed.by_address)
        signature.parameter(Scalar::Ptr, unnamed);
    else if (passed.aggregate)
        signature.parameter(passed.passing, unnamed);
    else
        signature.parameter(passed.scalar, unnamed);
}

void Lowering::abi_signature(const CallShape &shape, AbiSignature &out) const
{
    out.has_result = !shape.returns.is_void();
    if (out.has_result && !passed_as(shape.returns, true, out.result)) {
        out.described = Described::Nothing;
        return;
    }
    if (out.has_result && out.result.aggregate)
        out.signature.result(out.result.passing);
    else if (out.has_result)
        out.signature.result(out.result.scalar);
    if (shape.variadic)
        out.signature.variadic();
    const Passed pointer{.scalar = Scalar::Ptr};
    if (shape.member)
        out.add(pointer, false);
    if (shape.vtt)
        out.add(pointer, false);
    OwnedArray<Passed> parameters;
    for (const CallShape::Taken &taken : shape.parameters) {
        Passed p;
        if (!passed_as(taken.type, false, p)) {
            out.described = Described::WithoutParameters;
            return;
        }
        parameters.append(p);
    }
    uint32_t i = 0;
    for (const CallShape::Taken &taken : shape.parameters) {
        out.places.append(out.groups.size());
        out.add(parameters[i++], taken.unnamed);
        if (taken.object_size)
            out.add({.scalar = Scalar::U64}, taken.unnamed);
    }
}

void Lowering::incoming_pieces(const AbiSignature &abi, OwnedArray<Value> &out,
                               FunctionBuilder &b)
{
    /* (SPEC-vir.md 9.3: a scalar's piece, an object's in registers, or the
       address of one passed in memory) */
    uint32_t at = 0;
    for (const AbiSignature::Group &group : abi.groups) {
        const Passed &p = group.passed;
        if (!p.aggregate)
            out.append(b.parameter(at, p.scalar));
        else if (p.passing.kind != Passing::Kind::Registers)
            out.append(b.parameter(at, Scalar::Ptr));
        else
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                out.append(b.parameter_piece(at, k, p.passing.classes[k]));
        at++;
    }
}

/* a definition whose parameters the target's classification does not
   describe may leave them where they are: nothing but its body reads them
   (refused there), it does not destroy them, and no va_start counts them */
bool Lowering::ignores_parameters(const CallShape &shape) const
{
    for (const CallShape::Taken &taken : shape.parameters)
        if (destroyed_by_callee(taken.type))
            return false;
    return !shape.variadic;
}

/* (SPEC-vir.md 6.8: slots whose proposed places overlap may share bytes) */
Value Lowering::block_slot(uint64_t size, uint32_t alignment,
                           FunctionBuilder &b)
{
    uint64_t at = (block_bytes + alignment - 1) / alignment * alignment;
    block_bytes = at + size;
    stack_object = true;
    return b.slot(size, alignment, static_cast<int64_t>(at));
}

Value Lowering::object_slot(Variable v, FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(v.type());
    return block_slot(layout.size,
                      static_cast<uint32_t>(*v.object_alignment(context)), b);
}

Value Lowering::temporary(Type type, FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(type);
    return block_slot(layout.size, layout.alignment, b);
}

/* [dcl.init]/17.6.1: "If the initializer is a prvalue and the
   cv-unqualified version of the source type is the same class as the class
   of the destination, the initializer expression is used to initialize
   the destination object" (a call's result is made there, [stmt.return]);
   a glvalue's copy is its bytes ([class.copy.ctor]/14: trivial) */
void Lowering::initialize_object(Expression initializer, Value at,
                                 bool extended, FunctionBuilder &b,
                                 Optional<BaseSubobject> base, bool overlapping)
{
    initialize_unextended(initializer, at, extended, b, base, overlapping);
    if (Type type = initializer.type(); is_wide(type) && padded_width(type))
        extend_object(type, at, b);
}

void Lowering::initialize_unextended(Expression initializer, Value at,
                                     bool extended, FunctionBuilder &b,
                                     Optional<BaseSubobject> base,
                                     bool overlapping)
{
    if (initializer.kind() == ExpressionKind::LvalueToRvalue &&
        initializer.operand().type().as_atomic()) {
        Expression from = initializer.operand();
        AtomicAccess object = atomic_access(from.type(), address(from, b));
        Value kept = b.slot(object.size, object.align);
        atomic_load_into(object, kept, b);
        uint64_t size = context.layout(initializer.type())->size;
        uint32_t alignment = context.layout(initializer.type())->alignment;
        b.copy(at, alignment, kept, object.align, size);
        return;
    }
    /* [ext:clang_atomic]: an _Atomic object's value is its T's, its padding
       zero */
    if (initializer.type().as_atomic() &&
        initializer.kind() == ExpressionKind::Conversion &&
        initializer.conversion() == ConversionKind::ToAtomic) {
        ObjectLayout made = *context.layout(initializer.type());
        b.fill(at, made.alignment, 0, made.size);
        initialize_object(initializer.operand(), at, extended, b);
        return;
    }
    if (points_to_member_function(initializer.type())) {
        member_function_pointer(initializer, at, b);
        return;
    }
    Type type = initializer.type();
    /* (a call that is an assignment's operand has been made: wide_value
       copies its result) */
    if (is_wide(type) &&
        (!initializer.is_call() ||
         (assignment && assignment->operand == initializer) ||
         (common && common->operand == initializer)) &&
        wide_value(initializer, at, b))
        return;
    if (type.as_complex()) {
        /* (an assignment's operands, emitted before its object) */
        Optional<Value> held;
        if (assignment && assignment->operand == initializer)
            held = assignment->right;
        else if (initializer.kind() == ExpressionKind::Assigned && assignment)
            held = assignment->old_left;
        if (held) {
            uint32_t alignment = context.layout(type)->alignment;
            b.copy(at, alignment, *held, alignment, context.layout(type)->size);
            return;
        }
        if (ComplexLowering(*this, b).initialize(initializer, at))
            return;
    }
    if (type.as_vector()) {
        /* (an assignment's operands, emitted before its object) */
        Optional<Value> held;
        if (assignment && assignment->operand == initializer)
            held = assignment->right;
        else if (initializer.kind() == ExpressionKind::Assigned && assignment)
            held = assignment->old_left;
        uint32_t alignment = context.layout(type)->alignment;
        VectorLowering code(*this, b);
        if (held) {
            code.copy(at, alignment, *held, alignment,
                      context.layout(type)->size);
            return;
        }
        if (initializer.kind() == ExpressionKind::LvalueToRvalue) {
            Expression from = initializer.operand();
            Value source = address(from, b);
            if (from.type().is_volatile()) {
                code.volatile_copy(at, alignment, source,
                                   alignment_of(from, alignment),
                                   context.layout(type)->size);
                return;
            }
            code.copy(at, alignment, source, alignment_of(from, alignment),
                      context.layout(type)->size);
            return;
        }
        if (code.initialize(initializer, at))
            return;
    }
    ObjectLayout layout = *context.layout(type);
    if (initializer.kind() == ExpressionKind::Construct) {
        (void)call(initializer, b, at, base);
        return;
    }
    auto c = type.as_class();
    /* [class.mi]/4: any other expression makes a complete object, whose
       virtual bases are not where the most derived object's are */
    if (base && c->has_virtual_bases()) {
        refuse(initializer.where(), "class.base.init",
               "lowering this initializer of a base class with virtual bases");
        return;
    }
    /* a base's tail padding may hold what comes after it
       ([abi:class-types], its nvsize), as an overlapping member's (its
       dsize) */
    uint64_t whole = layout.size;
    if (base)
        layout.size = c->nonvirtual_size();
    else if (overlapping)
        layout.size = c->data_size();
    if (initializer.is_call()) {
        (void)call(initializer, b, at);
        return;
    }
    switch (initializer.kind()) {
    case ExpressionKind::Aggregate:
        if (type.as_array())
            initialize_array(initializer, at, extended, b);
        else
            initialize_aggregate(initializer, at, extended, b);
        return;
    /* [dcl.init]/8.2: zero-initialized ([dcl.init]/6.2: each member and
       base, padding as zero bits), then default-initialized */
    case ExpressionKind::ValueInitialize:
        zero_initialize(type, layout.size, at, b);
        if (base) {
            default_initialize(*c, at, b, base);
            return;
        }
        default_initialize(type, at, b);
        return;
    case ExpressionKind::BitCast:
        if (layout.size != whole) {
            Value made = temporary(type, b);
            bit_cast_object(initializer, made, b);
            b.copy(at, layout.alignment, made, layout.alignment, layout.size);
            return;
        }
        bit_cast_object(initializer, at, b);
        return;
    /* [expr.const]/13: an immediate invocation's object */
    case ExpressionKind::Constant:
        copy_constant(static_cast<uint32_t>(initializer.constant().low), at,
                      initializer.where(), b, layout.size);
        return;
    case ExpressionKind::StatementExpression:
        if (layout.size != whole) {
            refuse(initializer.where(), "ext:gnu_statement_expression",
                   "lowering a statement expression that makes a "
                   "potentially-overlapping subobject");
            return;
        }
        (void)statement_expression(initializer, b, at);
        return;
    case ExpressionKind::LvalueToRvalue: {
        if (type.as_array()) {
            copy_array(initializer, at, b);
            return;
        }
        Value from = address(initializer.operand(), b);
        /* (an empty one's byte may be another subobject's) */
        if (!c || !c->is_empty())
            b.copy(at, layout.alignment, from,
                   alignment_of(initializer.operand(), layout.alignment),
                   layout.size);
        else if (back_end.is_unoptimized())
            object_named(initializer.operand());
        /* [class.copy.ctor]/14: the subobjects are copied; the virtual
           table pointer is the new object's class's */
        if (c && !base && c->is_polymorphic())
            store_vtable_pointers(*c, at, none_value, b);
        return;
    }
    /* [expr.comma]/1: "The type and value of the result are the type and
       value of the right operand" */
    case ExpressionKind::Comma:
        discarded(initializer.left(), b);
        initialize_object(initializer.right(), at, false, b, base, overlapping);
        return;
    case ExpressionKind::Conditional:
        initialize_conditional(initializer, at, b, base, overlapping);
        return;
    default:
        refuse(initializer.where(), "dcl.init",
               "lowering this initializer of an object of class type");
        return;
    }
}

} // namespace cplusplus::sema2
