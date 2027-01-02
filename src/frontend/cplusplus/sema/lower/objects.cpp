/*
 * objects.cpp: objects of class type in the lowering (doc/PLAN-sema.md,
 * "Lowering"): their frame objects, their initialization by a copy or a
 * call, and how they are passed and returned ([abi:calls]: the target's
 * classification of their scalars, codegen::gen::PassingRules).  Ported from
 * vir-build's fields_of and argument passing (layout.cpp, calls.cpp,
 * function-body.cpp).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :lower;
import :model;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Field;
using codegen::gen::FunctionBuilder;
using codegen::gen::is_big;
using codegen::gen::is_extended;
using codegen::gen::is_half;
using codegen::gen::Passing;
using codegen::gen::PassingRules;
using codegen::gen::Scalar;
using codegen::gen::Value;
using codegen::gen::wide_passing;
using codegen::gen::WideKind;

/* [abi:calls]: the scalars an object of `type` at offset `base` is made of,
   in order of their offsets: of a class, its data members' ([abi:class-
   types] offsets), of an array, each element's; false for one holding a
   scalar the lowering has none for */
bool Lowering::fields_of(Type type, uint64_t base, OwnedArray<Field> &out) const
{
    /* ([impl.clang]: SysV has no class for _Atomic; passed_as takes the
       whole objects of such a type, this is a member's or an element's) */
    if (type.as_atomic() && back_end.target() == vir::Target::X8664linux) {
        out.append({.offset = base, .memory = true});
        return true;
    }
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
    if (is_big(kind)) {
        out.append({.offset = base, .memory = true});
        return true;
    }
    /* (two words) */
    if (kind != WideKind::None) {
        out.append(
            {.offset = base, .scalar = Scalar::I64, .wide_integer = true});
        out.append({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    /* [ext:gnu_complex]: the real part, then the imaginary */
    if (auto complex = type.as_complex()) {
        Type part = complex->part();
        return fields_of(part, base, out) &&
               fields_of(part, base + context.layout(part)->size, out);
    }
    /* [abi:member-pointers]: {ptr, adj}; Microsoft's is of one to three
       words, by the inheritance of its class */
    if (points_to_member_function(type) && held_in_memory(type)) {
        auto layout = context.layout(type);
        if (!layout)
            return false;
        for (uint64_t at = 0; at < layout->size; at += 8)
            out.append({.offset = base + at, .scalar = Scalar::I64});
        return true;
    }
    /* [ext:gnu_vector_size]: a whole register ([abi:calls]) */
    if (auto vector = type.as_vector();
        vector && is_extended(wide_kind(vector->element()))) {
        if (context.layout(type)->size == 16)
            return fields_of(vector->element(), base, out);
        out.append({.offset = base, .memory = true});
        return true;
    }
    if (auto vector = type.as_vector()) {
        auto layout = context.layout(type);
        const bool sysv = back_end.target() == vir::Target::X8664linux;
        bool wide =
            sysv && layout && (layout->size == 32 || layout->size == 64);
        bool words = vector->element().is_int128();
        /* (no base type of AAPCS64's homogeneous aggregates, and SysV's
           wider ones of __int128 whatever the registers) */
        if (layout && layout->size > 16 && (words || !sysv)) {
            out.append({.offset = base, .memory = true});
            return true;
        }
        /* (a class holding one is passed on arm64 by clang's rules for
           i128, which are none of the AAPCS64's: not yet) */
        if (words && !sysv)
            return false;
        /* ([impl.clang]: one of 1, 2 or 4 bytes is an integer's class, and no
           base type of a homogeneous aggregate) */
        if (layout &&
            (layout->size == 1 || layout->size == 2 || layout->size == 4)) {
            for (uint64_t byte = 0; byte < layout->size; byte++)
                out.append({.offset = base + byte, .scalar = Scalar::U8});
            return true;
        }
        if (!layout || is_bool_vector(*vector) ||
            (!scalar_of(vector->element()) && !words &&
             !is_half(wide_kind(vector->element()))) ||
            (layout->size != 16 && layout->size != 8 && !wide))
            return false;
        /* [impl.clang] SysV's <1 x double>, as GCC's, is of class MEMORY */
        if (sysv && layout->size == 8 &&
            scalar_of(vector->element()) == Scalar::F64) {
            out.append({.offset = base, .memory = true});
            return true;
        }
        out.append({.offset = base,
                    .scalar = Scalar::I64,
                    .vector = static_cast<uint8_t>(layout->size)});
        return true;
    }
    if (auto array = type.as_array()) {
        auto element = context.layout(array->element());
        /* (a flexible array member) */
        if (element && element->size && !array->states_bound()) {
            out.append({.offset = base, .no_elements = true});
            return true;
        }
        auto whole = context.layout(type);
        if (!element || !whole)
            return false;
        /* ([impl.clang], SysV: over 16 bytes, of several elements, it gives
           its class nothing: a union's vector may still be in a register) */
        if (back_end.target() == vir::Target::X8664linux && whole->size > 16 &&
            whole->size != element->size)
            return true;
        /* (AAPCS64, [impl.clang]: one without elements keeps a class from being
           homogeneous) */
        if (!whole->size && element->size) {
            out.append({.offset = base, .no_elements = true});
            return true;
        }
        for (uint64_t at = 0; at < whole->size; at += element->size)
            if (!fields_of(array->element(), base + at, out))
                return false;
        return true;
    }
    auto class_ = type.as_class();
    if (!class_)
        return false;
    if (back_end.target() != vir::Target::X8664linux)
        return class_fields_of(*class_, base, out);
    /* [abi:calls], SysV's: "If a C++ object is non-trivial for the purpose
       of calls", class MEMORY (a subobject of a class that trivial_abi was
       dropped from, settle_trivial_abi) */
    auto nontrivial = class_->is_nontrivial_for_calls();
    auto whole = context.layout(type);
    if (!nontrivial || !whole)
        return false;
    bool memory = *nontrivial || sysv_in_memory(*class_, whole->size);
    uint32_t first = out.size();
    if (!memory && !class_fields_of(*class_, base, out))
        return false;
    /* SysV 3.2.3, "post merger cleanup": over 16 bytes, SSE and SSEUPs (a
       vector at its start), or in memory, a member's class too */
    if (!memory && whole->size > 16) {
        memory = true;
        for (uint32_t i = first; i < out.size(); i++)
            memory = memory && (out[i].vector < 16 || out[i].offset != base);
    }
    if (memory)
        out.append({.offset = base, .memory = true});
    return true;
}

/* [impl.clang], SysV: a class of class MEMORY for its form alone: one that ends
   in a flexible array member; one of over 16 bytes, no union, with a member
   of another size, an empty one too */
bool Lowering::sysv_in_memory(Class c, uint64_t size) const
{
    if (c.has_flexible_array_member())
        return true;
    if (size <= 16 || c.key() == ClassKey::Union)
        return false;
    bool other_size = false;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member || (member->bit_width() && member->name() == Name(0)))
            continue;
        auto layout = context.layout(member->type());
        other_size = other_size || !layout || layout->size != size;
    }
    return other_size;
}

/* ... those of the bases and members of `c` */
bool Lowering::class_fields_of(Class c, uint64_t base,
                               OwnedArray<Field> &out) const
{
    for (BaseClass b : c.bases())
        if (!fields_of(Type::of_class(b.base), base + b.offset, out))
            return false;
    for (Declaration d : c.members()) {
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
        /* (the padding bits of one wider than its type are of its class) */
        if (member)
            for (uint32_t bit = 64; bit < member->declared_bit_width();
                 bit += 64)
                out.append({.offset = base + member->offset() + bit / 8,
                            .scalar = Scalar::U8});
    }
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
   class, virtual function, private or protected member, non-trivial
   destructor, or constructor (a template's too) or assignment operator the
   user provided */
static bool returned_in_memory(Class c)
{
    if (!c.bases().empty() || c.is_polymorphic() ||
        c.has_nontrivial_destructor() ||
        (c.data_member_access() & ~static_cast<uint8_t>(MemberAccess::Public)))
        return true;
    for (Declaration d : c.members()) {
        if (auto generic = d.as_template())
            if (auto pattern = generic->pattern())
                d = *pattern;
        if (auto f = d.as_function();
            f && f->is_constructor() && !f->is_defaulted() && !f->is_deleted())
            return true;
    }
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
    out.aggregate = true;
    PassingRules rules = passing_rules();
    if (WideKind kind = wide_kind(type);
        kind != WideKind::None && !is_big(kind)) {
        out.passing = wide_passing(passing_rules(), wide_kind(type), result);
        return true;
    }
    if (auto vector = type.as_vector())
        return vector_passed_as(*vector, false, result, out.passing);
    auto layout = context.layout(type);
    if (!layout)
        return false;
    codegen::gen::Extent extent = {.size = layout->size,
                                   .align = layout->alignment,
                                   .natural_align = layout->alignment};
    /* (a pair, in two z registers, is no group VIR has) */
    if (type.is_scalable_pair())
        return false;
    if (type.is_scalable()) {
        out.passing = PassingRules::in_memory(extent, result);
        out.passing.scalable = true;
        return true;
    }
    if (type.as_atomic())
        if (auto vector = type.atomic_value().as_vector())
            return vector_passed_as(*vector, true, result, out.passing);
    if (type.as_atomic())
        return rules.atomic_aggregate(extent, result, out.passing);
    if (auto complex = type.as_complex();
        complex && wide_kind(complex->part()) == WideKind::X87) {
        out.passing =
            rules.extended(codegen::gen::Extended::X87Complex, result);
        return true;
    }
    /* [abi:non-trivial-parameters]: a class non-trivial for the purposes of
       calls is passed by the address of the caller's temporary, returned in
       an object the caller provides (known: the analysis asked of each
       function's and call's types) */
    if (auto c = type.as_class()) {
        auto nontrivial = c->is_nontrivial_for_calls();
        if (!nontrivial)
            return false;
        out.by_address = *nontrivial && !result;
        if (*nontrivial ||
            (result && context.microsoft_layout() && returned_in_memory(*c))) {
            out.passing = PassingRules::in_memory(extent, result);
            return true;
        }
        extent.natural_align = c->natural_alignment();
    }
    if (rules.aggregate_by_size(extent, result, out.passing))
        return true;
    OwnedArray<Field> fields;
    return fields_of(type, 0, fields) &&
           rules.aggregate(fields.data(), fields.size(), extent, result,
                           out.passing);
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

Lowering::Passed Lowering::passed_as_variadic(Passed p) const
{
    if (p.aggregate) {
        p.passing = passing_rules().variadic(p.passing);
        return p;
    }
    p.as_integer = p.scalar == Scalar::F32 || p.scalar == Scalar::F64;
    return p;
}

/* the scalar whose register a scalar is in */
Scalar Lowering::piece_scalar(const Passed &p)
{
    if (!p.as_integer)
        return p.scalar;
    if (p.scalar == Scalar::F32)
        return Scalar::U32;
    return Scalar::U64;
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
        signature.parameter(piece_scalar(passed), unnamed);
}

bool Lowering::structor_returns_object(bool destructor) const
{
    /* (WebAssembly's C++ ABI: as Apple's arm64, clang's
       WebAssemblyCXXABI::HasThisReturn) */
    return back_end.target() == vir::Target::A64Darwin ||
           vir::target_is_wasm(back_end.target()) ||
           (context.microsoft_layout() && !destructor);
}

bool Lowering::returns_object(Function f) const
{
    bool destructor = f.name().is_destructor();
    return (destructor || f.is_constructor()) &&
           structor_returns_object(destructor);
}

void Lowering::abi_signature(const CallShape &shape, AbiSignature &out) const
{
    out.has_result = !shape.returns.is_void();
    if (out.has_result && !passed_as(shape.returns, true, out.result)) {
        out.described = Described::Nothing;
        return;
    }
    if (shape.returns_object) {
        out.has_result = true;
        out.result = {.scalar = Scalar::Ptr};
    }
    /* (Microsoft, "ARM64 ABI conventions", return values: "All other types
       use this convention: the caller allocates a block of memory ... and
       passes its address as an additional argument to the function in x0, or
       x1 if $this is passed in x0 ... The callee returns the address ... in
       x0") */
    auto class_returned = shape.returns.as_class();
    const bool windows_arm64 = back_end.target() == vir::Target::A64Windows;
    const bool by_address =
        class_returned && context.microsoft_layout() &&
        (shape.member ||
         (windows_arm64 &&
          (class_returned->is_nontrivial_for_calls().value_or(false) ||
           returned_in_memory(*class_returned))));
    if (by_address) {
        out.result_is_parameter = true;
        auto layout = context.layout(shape.returns);
        out.result.passing = PassingRules::in_memory(
            {.size = layout->size, .align = layout->alignment}, true);
        out.signature.result(Scalar::Ptr);
    } else if (out.has_result && out.result.aggregate)
        out.signature.result(out.result.passing);
    else if (out.has_result)
        out.signature.result(out.result.scalar);
    if (shape.variadic)
        out.signature.variadic();
    if (shape.convention == CallingConvention::PreserveNone)
        out.signature.preserve_none();
    const Passed pointer{.scalar = Scalar::Ptr};
    if (shape.member)
        out.add(pointer, false);
    if (out.result_is_parameter) {
        out.result_group = out.groups.size();
        out.add(pointer, false);
    }
    using Hidden = CallShape::Hidden;
    bool last = shape.hidden == Hidden::MostDerived && !shape.variadic;
    Passed hidden = pointer;
    if (shape.hidden != Hidden::Vtt)
        hidden.scalar = Scalar::I32;
    if (shape.hidden != Hidden::None && !last) {
        out.hidden_group = out.groups.size();
        out.add(hidden, false);
    }
    OwnedArray<Passed> parameters;
    for (const CallShape::Taken &taken : shape.parameters) {
        Passed p;
        if (!passed_as(taken.type, false, p)) {
            out.described = Described::WithoutParameters;
            if (last)
                out.described = Described::Nothing;
            return;
        }
        if (taken.unnamed)
            p.passing = codegen::gen::PassingRules::unnamed(p.passing);
        if (shape.variadic && windows_arm64)
            p = passed_as_variadic(p);
        parameters.append(p);
    }
    /* (size_t) */
    Scalar size_scalar = Scalar::U64;
    if (word_bytes() == 4)
        size_scalar = Scalar::U32;
    uint32_t i = 0;
    for (const CallShape::Taken &taken : shape.parameters) {
        out.places.append(out.groups.size());
        out.add(parameters[i++], taken.unnamed);
        if (taken.object_size)
            out.add({.scalar = size_scalar}, taken.unnamed);
    }
    if (last) {
        out.hidden_group = out.groups.size();
        out.add(hidden, false);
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
        if (p.as_integer) {
            const Scalar bits = piece_scalar(p);
            vir::Type type = vir::Type::F64;
            if (p.scalar == Scalar::F32)
                type = vir::Type::F32;
            out.append(
                b.bitcast(b.from_piece(b.parameter(at, bits), bits), type));
        } else if (!p.aggregate)
            out.append(b.parameter(at, p.scalar));
        else if (p.passing.kind != Passing::Kind::Registers)
            out.append(b.parameter(at, Scalar::Ptr));
        else {
            codegen::gen::Pieces pieces;
            at = b.parameter_pieces(at, p.passing, pieces.data());
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                out.append(pieces[k]);
            continue;
        }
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
Value Lowering::block_slot(uint64_t size, uint32_t alignment, Type type,
                           FunctionBuilder &b)
{
    uint64_t at = valign_up(block_bytes, alignment);
    block_bytes = at + size;
    return b.slot(size, alignment, static_cast<int64_t>(at), slot_holds(type));
}

uint32_t Lowering::slot_holds(Type type) const
{
    return back_end.protects_stack() ? arrays_held(type, false) : 0;
}

uint32_t Lowering::arrays_held(Type type, bool is_member) const
{
    if (auto array = type.as_array()) {
        auto layout = context.layout(type);
        auto element = context.layout(array->element());
        if (!layout || !element)
            return 0;
        const bool characters = element->size == 1 &&
                                !array->element().as_class() &&
                                !array->element().as_array();
        return vir::slot_holds_array(
            layout->size,
            characters || (back_end.guards_any_array() && !is_member));
    }
    auto c = type.as_class();
    if (!c)
        return 0;
    uint32_t held = 0;
    for (BaseClass base : c->bases())
        held |= arrays_held(Type::of_class(base.base), true);
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            held |= arrays_held(member->type(), true);
    return held;
}

Value Lowering::object_slot(Variable v, FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(v.type());
    return block_slot(layout.size,
                      static_cast<uint32_t>(*v.object_alignment(context)),
                      v.type(), b);
}

Value Lowering::temporary(Type type, FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(type);
    return block_slot(layout.size, layout.alignment, type, b);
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
        codegen::gen::AtomicAccess object =
            atomic_access(from.type(), accessed_address(from, b));
        Value kept = b.slot(object.size, object.align);
        atomics(b).load(object, kept);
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
            Value source = accessed_address(from, b);
            if (from.type().is_volatile()) {
                code.volatile_copy({.address = at, .align = alignment},
                                   {.address = source,
                                    .align = alignment_of(from, alignment),
                                    .is_volatile = true},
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
       virtual bases are not where the most derived object's are; but a
       value-initialized one ([dcl.init]/8.2), whose virtual bases are the
       most derived object's to make */
    if (base && c->has_virtual_bases() &&
        initializer.kind() != ExpressionKind::ValueInitialize) {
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
        if (base && c->has_virtual_bases() && context.microsoft_layout())
            zero_initialize_base(*c, at, b);
        else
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
        Value from;
        if (is_wide(type))
            from = accessed_address(initializer.operand(), b);
        else
            from = address(initializer.operand(), b);
        if (type.is_scalable()) {
            copy_scalable(type, at, from, b);
            return;
        }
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
    case ExpressionKind::Await:
        initialize_object(await(initializer, b), at, false, b, base,
                          overlapping);
        return;
    case ExpressionKind::Conditional:
        initialize_conditional(initializer, at, extended, b, base, overlapping);
        return;
    default:
        refuse(initializer.where(), "dcl.init",
               "lowering this initializer of an object of class type");
        return;
    }
}

} // namespace cplusplus::sema

} // extern "C++"
