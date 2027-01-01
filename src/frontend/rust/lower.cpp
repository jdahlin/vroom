/*
 * lower.cpp: a crate's functions in turn, how values are passed, and values
 * in memory (lower.h).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string_view>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

using codegen::gen::Field;

Scalar scalar_of(const Type &t)
{
    switch (t.kind) {
    case Type::Kind::Bool:
        return Scalar::Bool;
    case Type::Kind::Character:
        return Scalar::U32;
    case Type::Kind::Float:
        if (t.is_half())
            return Scalar::U16;
        if (t.bits == 32)
            return Scalar::F32;
        return Scalar::F64;
    case Type::Kind::Adt:
        return t.adt->tag;
    case Type::Kind::Integer:
        break;
    default:
        return Scalar::Ptr;
    }
    switch (t.bits) {
    case 8:
        if (t.is_signed)
            return Scalar::I8;
        return Scalar::U8;
    case 16:
        if (t.is_signed)
            return Scalar::I16;
        return Scalar::U16;
    case 32:
        if (t.is_signed)
            return Scalar::I32;
        return Scalar::U32;
    default:
        if (t.is_signed)
            return Scalar::I64;
        return Scalar::U64;
    }
}

Form CrateLowering::form_of(Type *t)
{
    if (!program.layout_of(t).size)
        return Form::Nothing;
    switch (t->kind) {
    case Type::Kind::Tuple:
    case Type::Kind::Array:
    case Type::Kind::Closure:
        return Form::Memory;
    case Type::Kind::Integer:
        if (t->is_wide())
            return Form::Memory;
        return Form::Scalar;
    case Type::Kind::Reference:
    case Type::Kind::Pointer:
        if (program.unsized_tail(t->element))
            return Form::Memory;
        return Form::Scalar;
    case Type::Kind::Adt:
        if (Program::is_plain_enum(*t) && !t->adt->has_wide_tag)
            return Form::Scalar;
        return Form::Memory;
    case Type::Kind::Float:
        if (t->is_quad())
            return Form::Memory;
        return Form::Scalar;
    default:
        return Form::Scalar;
    }
}

/* ---- signatures ---- */

/* a repr(simd) type that is in one register, or a pair of them */
bool CrateLowering::is_vector(Type *t)
{
    constexpr uint64_t one = 16, wide = 32;
    if (!t->is(Type::Kind::Adt) || !t->adt->representation.is_simd)
        return false;
    const uint64_t size = program.layout_of(t).size;
    return size == one ||
           (size == wide && object.target() == vir::Target::X8664linux);
}

/* whether extern "C" has the t in a register of 32 bytes (SysV 3.2.3: one such
   vector and nothing else) */
bool CrateLowering::is_wide_vector(Type *t)
{
    constexpr uint64_t wide = 32;
    if (object.is_windows() || program.layout_of(t).size != wide)
        return false;
    OwnedArray<Field> fields;
    scalar_fields(t, 0, fields);
    return fields.size() == 1 && fields[0].vector == wide;
}

/* the scalars in t, for the target's passing rules */
void CrateLowering::scalar_fields(Type *t, uint64_t at, OwnedArray<Field> &out)
{
    const Layout &layout = program.layout_of(t);
    switch (form_of(t)) {
    case Form::Nothing:
        return;
    case Form::Scalar:
        out.push_back({.offset = at, .scalar = scalar_of(*t)});
        return;
    case Form::Memory:
        break;
    }
    if (t->is_wide()) {
        out.push_back({.offset = at, .scalar = Scalar::U64});
        out.push_back({.offset = at + 8, .scalar = Scalar::U64});
        return;
    }
    /* (all three ABIs have it where they have a vector) */
    if (t->is_quad()) {
        out.push_back(
            {.offset = at, .vector = static_cast<uint8_t>(layout.size)});
        return;
    }
    if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer)) {
        out.push_back({.offset = at, .scalar = Scalar::Ptr});
        out.push_back({.offset = at + 8, .scalar = Scalar::U64});
        return;
    }
    if (t->is(Type::Kind::Array)) {
        uint64_t stride = program.layout_of(t->element).size;
        for (uint64_t i = 0; i < t->length; i++)
            scalar_fields(t->element, at + i * stride, out);
        return;
    }
    if (is_vector(t)) {
        out.push_back(
            {.offset = at, .vector = static_cast<uint8_t>(layout.size)});
        return;
    }
    if (t->is_coroutine()) {
        /* (what is where depends on how far it is) */
        for (uint64_t i = 0; i < layout.size; i++)
            out.push_back({.offset = at + i, .scalar = Scalar::U8});
        return;
    }
    if (t->is(Type::Kind::Adt) && t->adt->is_enum && !layout.is_tagless &&
        !layout.is_single)
        out.push_back({.offset = at, .scalar = layout.own_tag});
    if (t->is(Type::Kind::Adt) && t->adt->has_wide_tag && !layout.is_single)
        out.push_back({.offset = at + 8, .scalar = t->adt->tag});
    for (const List<FieldLayout> &variant : layout.variants)
        for (const FieldLayout &field : variant)
            scalar_fields(field.type, at + field.offset, out);
}

Passing CrateLowering::passing_of(Type *t, bool is_result)
{
    const Layout &layout = program.layout_of(t);
    codegen::gen::PassingRules rules{.target = object.target(),
                                     .microsoft = object.is_windows()};
    if (t->is_wide())
        return rules.extended(codegen::gen::Extended::Int128, is_result);
    if (t->is_quad())
        return rules.extended(codegen::gen::Extended::Binary128, is_result);
    codegen::gen::Extent extent{.size = layout.size,
                                .align = layout.align,
                                .natural_align = layout.align};
    Passing passing;
    if (is_vector(t) &&
        rules.vector({.size = layout.size, .align = layout.align}, is_result,
                     passing))
        return passing;
    if (rules.aggregate_by_size(extent, is_result, passing))
        return passing;
    OwnedArray<Field> fields;
    scalar_fields(t, 0, fields);
    if (!rules.aggregate(fields.data(), fields.size(), extent, is_result,
                         passing))
        VBUG("no rule passes a Rust aggregate");
    return passing;
}

void CrateLowering::add_parameter(Signature &signature, Type *t,
                                  bool is_unnamed)
{
    switch (form_of(t)) {
    case Form::Nothing:
        return;
    case Form::Scalar:
        signature.parameter(scalar_of(*t), is_unnamed);
        return;
    case Form::Memory:
        /* (C's is an array of one, so what is passed is its address) */
        if (program.is_lang(*t, "va_list"))
            signature.parameter(Scalar::Ptr, is_unnamed);
        else
            signature.parameter(passing_of(t, false), is_unnamed);
        return;
    }
}

void CrateLowering::add_result(Signature &signature, Type *t)
{
    switch (form_of(t)) {
    case Form::Nothing:
        return;
    case Form::Scalar:
        signature.result(scalar_of(*t));
        return;
    case Form::Memory:
        signature.result(passing_of(t, true));
        return;
    }
}

/* ---- the crate ---- */

Symbol CrateLowering::c_function(const char *name)
{
    OwnedArray<char> text;
    for (const char *c = name; *c; c++)
        text.push_back(*c);
    return object.declare_function(text);
}

Symbol CrateLowering::body_symbol(const Type &definition)
{
    if (definition.tracked_symbol)
        return definition.tracked_symbol;
    return definition.symbol;
}

void CrateLowering::name_function(Type *definition, OwnedArray<char> &out)
{
    if (is_too_deep)
        return; /* (nothing is written; a name may be long) */
    if (definition->function->link_name)
        program.types.write(out, definition->function->link_name);
    else
        mangle_function(program, definition, out);
}

bool is_for_others(const Unit &unit, const Module &of)
{
    if (unit.made_part == MadePart::StandardLibrary)
        return of.in_core;
    return unit.made_part == MadePart::OneCrate && of.is_compiled(unit.root);
}

bool is_exported(const Program &program, const Type &definition)
{
    const Function &f = *definition.function;
    if (is_for_others(program.unit, *f.module))
        return !is_made_where_used(definition);
    const bool is_trait_method = f.trait || (f.impl && f.impl->trait);
    return f.link_name || (f.visibility.is_public() && !is_trait_method &&
                           f.module->root() == program.unit.root &&
                           definition.arguments.empty());
}

/* what core and alloc leave to the program, std has; null: it does not */
static Function *left_to_standard(const Program &program, const Function &f)
{
    Unit &unit = program.unit;
    if (f.body || f.trait || !f.module->in_core || !unit.standard)
        return nullptr;
    for (Function *own : unit.functions)
        if (own->body && own->name == f.name &&
            (own->module == unit.standard || own->module == unit.library ||
             own->is_internal))
            return own;
    return nullptr;
}

/* ... __rust_alloc and the like of a program with a #[global_allocator]:
   std's __rust_alloc_by<A> */
static Type *of_allocator(Program &program, const Function &f)
{
    Unit &unit = program.unit;
    constexpr std::string_view start = "__rust_";
    const std::string_view name(unit.text_of(f.name),
                                static_cast<size_t>(unit.length_of(f.name)));
    if (!unit.allocator || f.body || !f.module->in_core ||
        !name.starts_with(start))
        return nullptr;
    const Definitions *own = unit.definitions(
        unit.standard,
        unit.intern(unit.pool.text(name.data(), name.size(), "_by", 3, "")));
    if (!own || !own->function)
        return nullptr;
    Type *of = program.constant_type(*unit.allocator);
    return program.types.definition(own->function, unit.pool.list(&of, 1));
}

/* ... what a panic and an allocation that fails call, of a program that has a
   #[panic_handler] or an #[alloc_error_handler] */
static Type *of_handlers(Program &program, const Function &f)
{
    Unit &unit = program.unit;
    if (f.body || !f.module->in_core)
        return nullptr;
    if (unit.panic_handler && unit.is_named(f.name, "panic_impl"))
        return program.types.definition(unit.panic_handler, {});
    if (!unit.is_named(f.name, "__rust_alloc_error_handler"))
        return nullptr;
    std::string_view name = "__rust_alloc_error_panic";
    OwnedArray<Type *> handler;
    if (unit.allocation_handler) {
        name = "__rust_alloc_error_of";
        handler.push_back(
            program.types.definition(unit.allocation_handler, {}));
    } else if (!unit.panic_handler) {
        return nullptr;
    }
    const Definitions *own = unit.definitions(unit.standard, unit.intern(name));
    if (!own || !own->function)
        return nullptr;
    return program.types.definition(own->function, unit.pool.list(handler));
}

/* a function that each object with a call of it has a copy of, though it is not
   generic.  (A closure in it may be its result: that is made with it) */
static bool is_copied(const Function &f)
{
    return f.is_inline || f.inherits_overflow || f.returns_opaque();
}

bool is_made_where_used(const Type &definition)
{
    const Function &f = *definition.function;
    return !f.link_name && (!definition.arguments.empty() || is_copied(f));
}

/* the instance that is made for one: a crate's function checks what that crate's
   options say.  One that is made where it is used, as a generic one is, checks
   what the function that asks for it does, so that there may be more than one;
   but for one whose result's type is its own (checks_in) */
Type *CrateLowering::with_checks(Type *definition) const
{
    const Function &f = *definition->function;
    if (program.unit.checks.size() == 1 || definition->checks || !f.body ||
        f.returns_opaque())
        return definition;
    uint32_t by = f.module->root()->checks;
    if (is_made_where_used(*definition))
        by = checks;
    if (!by)
        return definition;
    return program.types.with_checks(*definition, by);
}

Symbol CrateLowering::called_symbol(Type *definition)
{
    if (program.is_resuming(*definition))
        return callable_symbol(definition, program.is_tracked(definition));
    if (Type *own = program.implementation_of(definition))
        definition = own;
    definition = with_checks(definition);
    if (definition->function->has_other_in_constant) {
        const Symbol symbol = function_symbol(definition);
        while (own_in_constant.size() <= symbol)
            own_in_constant.push_back(nullptr);
        own_in_constant[symbol] = definition;
        return symbol;
    }
    if (!program.is_tracked(definition))
        return function_symbol(definition);
    if (definition->tracked_symbol)
        return definition->tracked_symbol;
    const Function &f = *definition->function;
    OwnedArray<char> name;
    name_function(definition, name);
    /* (a foreign one, which is told where from as well) */
    if (!f.body) {
        definition->tracked_symbol = object.declare_function(name);
        return definition->tracked_symbol;
    }
    if (is_only_declared(*definition, name)) {
        definition->tracked_symbol = object.declare_function(name);
        find_in_library(definition, definition->tracked_symbol);
        return definition->tracked_symbol;
    }
    definition->tracked_symbol = object.define_function(
        name, is_exported(program, *definition) || f.placement.is_weak);
    place(definition->tracked_symbol, f.placement);
    if (f.placement.align)
        object.align(definition->tracked_symbol, f.placement.align);
    allow_features(definition->tracked_symbol, definition->function->features);
    ask_for(definition);
    return definition->tracked_symbol;
}

/* a function with a body that another object has: the library's.  In that, what
   the compiler refuses is left undefined: a program that needs it is not
   linked */
bool CrateLowering::is_only_declared(const Type &definition,
                                     const OwnedArray<char> &name) const
{
    const Function &f = *definition.function;
    const Unit &unit = program.unit;
    if (!f.body || f.module->is_compiled(unit.root))
        return false;
    if (unit.made_part == MadePart::StandardLibrary)
        return f.body->refused != nullptr;
    if (!unit.follows_crates)
        return true;
    return library.is_open() && !is_made_where_used(definition) &&
           library.has(name);
}

/* (a run at compile time makes it after all: make_now) */
void CrateLowering::find_in_library(Type *definition, Symbol symbol)
{
    while (in_library.size() <= symbol)
        in_library.push_back(nullptr);
    in_library[symbol] = definition;
    if (definition->function->module->in_core &&
        program.unit.is_named(definition->function->name, "__open_panic"))
        panic_symbols[0] = symbol;
    if (definition->function->module->in_core &&
        program.unit.is_named(definition->function->name, "panic_impl"))
        panic_symbols[1] = symbol;
}

/* the function that calls what an object's table has for the trait's function */
Symbol CrateLowering::dispatching_symbol(Type *definition)
{
    const Function &f = *definition->function;
    definition->symbol = private_function(".Ldispatching.%u");
    const vir::ContextScope inner;
    lower_body(definition, definition->symbol, Role::Untracked,
               program.lowered_signature(definition), f.at);
    return definition->symbol;
}

Symbol CrateLowering::function_symbol(Type *definition)
{
    if (program.is_resuming(*definition))
        return callable_symbol(definition);
    const bool is_through_table = program.is_through_table(*definition);
    if (Type *own = program.implementation_of(definition);
        own && !is_through_table)
        definition = own;
    if (!is_through_table)
        definition = with_checks(definition);
    if (definition->symbol)
        return definition->symbol;
    const Function &f = *definition->function;
    if (Type *own = of_allocator(program, f)) {
        definition->symbol = function_symbol(own);
        return definition->symbol;
    }
    if (Type *own = of_handlers(program, f)) {
        definition->symbol = function_symbol(own);
        if (program.unit.is_named(f.name, "panic_impl"))
            panic_symbols[1] = definition->symbol;
        return definition->symbol;
    }
    if (f.implementable && f.implementable->implementation) {
        Function *own = f.implementable->implementation->function;
        definition->symbol = function_symbol(program.types.definition(own, {}));
        return definition->symbol;
    }
    if (Function *own = left_to_standard(program, f)) {
        definition->symbol = function_symbol(program.types.definition(own, {}));
        return definition->symbol;
    }
    if (is_through_table)
        return dispatching_symbol(definition);
    if (f.trait && !f.body) {
        /* (the check of the call has found one) */
        definition->symbol = private_function(".Lmissing.%u");
        if (!program.unit.failures()) {
            const Spelled called(program.types, definition);
            program.unit.error(f.at, nullptr,
                               "a call whose impl is not found is not "
                               "supported yet: `%s`",
                               called.c_str());
        }
        return definition->symbol;
    }
    /* (one that is not called by its name: evaluate_call has seen the others) */
    if (!has_good_immediate(*definition)) {
        Location at = f.at;
        if (instance)
            at = instance->function->at;
        refuse_immediate(at);
    }
    /* (what C's library does for core's intrinsics is called as f64's) */
    if (f.is_c && !f.module->in_core)
        require_narrow(f.at, program.lowered_signature(definition));
    OwnedArray<char> name;
    const bool is_tracked = program.is_tracked(definition);
    const bool is_global = is_exported(program, *definition);
    if (is_tracked) {
        definition->symbol = private_function(".Luntracked.%u");
    } else if (definition->is_by_lanes) {
        definition->symbol = private_function(".Lby_lanes.%u");
    } else {
        name_function(definition, name);
        if (is_only_declared(*definition, name)) {
            definition->symbol = object.declare_function(name);
            find_in_library(definition, definition->symbol);
            return definition->symbol;
        }
        if (!f.body || f.is_naked || f.is_text) {
            definition->symbol = object.declare_function(name);
            /* (their text defines them) */
            if (f.body)
                ask_for(definition);
            return definition->symbol;
        }
        definition->symbol =
            object.define_function(name, is_global || f.placement.is_weak);
        place(definition->symbol, f.placement);
        if (f.placement.align)
            object.align(definition->symbol, f.placement.align);
    }
    allow_features(definition->symbol, f.features);
    if (is_tracked) {
        const vir::ContextScope inner;
        lower_body(definition, definition->symbol, Role::Untracked,
                   program.lowered_signature(definition), f.at);
        return definition->symbol;
    }
    if (f.module->in_core && program.unit.is_named(f.name, "__open_panic"))
        panic_symbols[0] = definition->symbol;
    if (f.module->in_core && program.unit.is_named(f.name, "panic_impl"))
        panic_symbols[1] = definition->symbol;
    ask_for(definition);
    return definition->symbol;
}

void CrateLowering::place(Symbol s, const Placement &placement)
{
    std::string_view section;
    if (placement.section)
        section = {
            program.unit.text_of(placement.section),
            static_cast<size_t>(program.unit.length_of(placement.section))};
    object.place(s, section, placement.is_weak, placement.is_kept);
}

/* its body is made later */
/* the instance that is made is the first that needs this one.  An instance
   whose code is made, a coroutine's among them, has been through here, so that
   nothing is asked for by what it asked for itself */
void CrateLowering::note_asker(Type *definition)
{
    if (definition->has_asker)
        return;
    definition->has_asker = true;
    if (instance != definition)
        definition->asked_by = instance;
}

void CrateLowering::ask_for(Type *definition)
{
    const Function &f = *definition->function;
    /* (rustc's limit is its recursion_limit too) */
    constexpr uint32_t deepest = 128, most_parts = 1u << 16;
    note_asker(definition);
    uint32_t instances = 0;
    for (const Type *t = definition; t && !t->arguments.empty();
         t = t->asked_by)
        if (t->function == definition->function)
            instances++;
    if (instances <= deepest && definition->parts <= most_parts) {
        pending.push_back(definition);
    } else if (!is_too_deep) {
        is_too_deep = true;
        Location at = program.working_at;
        if (!at.at)
            at = f.at;
        program.unit.error(
            at, nullptr,
            "reached the recursion limit while instantiating `%.*s`",
            program.unit.length_of(f.name), program.unit.text_of(f.name));
    }
}

/* core's Location { file, line, column } */
Symbol CrateLowering::location_symbol(Location at)
{
    at = program.unit.outermost_call(at);
    size_t first = 0, last = locations.size();
    while (first < last) {
        const size_t middle = first + (last - first) / 2;
        if (locations[middle].at < at.at)
            first = middle + 1;
        else
            last = middle;
    }
    if (first < locations.size() && locations[first].at == at.at)
        return locations[first].symbol;
    const Place place = program.unit.place_of(at);
    OwnedArray<uint8_t> path;
    for (const char *c = program.unit.path_in_program(*place.source); *c; c++)
        path.push_back(static_cast<uint8_t>(*c));
    const uint64_t length = path.size();
    /* (Location::file_as_c_str) */
    path.push_back(0);
    Type *location = program
                         .lowered_signature(program.types.definition(
                             program.prelude_function("__location"), {}))
                         .result->element;
    const Layout &layout = program.layout_of(location);
    const List<FieldLayout> &fields = layout.variants[0];
    StaticData data = {};
    resize_to_zeros(data, layout.size);
    write_address(data, fields[0].offset,
                  object.string({.items = path.data(), .count = path.size()}));
    write_bytes(data, fields[0].offset + 8, length, 8);
    write_bytes(data, fields[1].offset, place.line, 4);
    write_bytes(data, fields[2].offset, place.column, 4);
    const Symbol made = constant_data(data, layout.align);
    locations.push_back({});
    for (size_t i = locations.size() - 1; i > first; i--)
        locations[i] = locations[i - 1];
    locations[first] = {.at = at.at, .symbol = made};
    return made;
}

/* whether an instruction has the constant it is given */
bool CrateLowering::has_good_immediate(const Type &definition) const
{
    const Function &f = *definition.function;
    if (!f.immediate_bits || definition.arguments.empty())
        return true;
    return !(definition.arguments[0]->length >> f.immediate_bits);
}

void CrateLowering::refuse_immediate(Location at)
{
    program.unit.error(at, "E0080",
                       "the constant is not one that the instruction has");
}

/* whether an f16 is in a t, which C has in a floating-point register */
bool CrateLowering::has_half(Type *t)
{
    if (t->is_half())
        return true;
    if (t->is(Type::Kind::Array))
        return has_half(t->element);
    bool has = false;
    if (t->is(Type::Kind::Adt) || t->is(Type::Kind::Tuple))
        for (const List<FieldLayout> &fields : program.layout_of(t).variants)
            for (const FieldLayout &field : fields)
                has = has || has_half(field.type);
    return has;
}

/* no parameter or result of an extern "C" function is in a register of 32
   bytes, or an f16 */
void CrateLowering::require_narrow(Location at, const SignatureTypes &types)
{
    bool is_wide = is_wide_vector(types.result);
    bool is_half = has_half(types.result);
    for (Type *t : types.parameters) {
        is_wide = is_wide || is_wide_vector(t);
        is_half = is_half || has_half(t);
    }
    if (is_half)
        program.unit.unsupported(
            at, "an `f16` by value in an `extern \"C\"` function");
    if (is_wide)
        program.unit.unsupported(
            at, "a `__m256i` by value in an `extern \"C\"` function");
}

void CrateLowering::allow_features(Symbol function, Features features)
{
    if (!features || program.unit.architecture() != "x86_64")
        return;
    OwnedArray<char> names;
    write_features(features, names);
    object.allow(function, names);
}

Symbol CrateLowering::closure_symbol(Type *closure)
{
    if (closure->symbol)
        return closure->symbol;
    if (closure->closure->is_once) {
        closure->symbol = private_function(".Lmoved.%u");
    } else {
        OwnedArray<char> name;
        if (!is_too_deep)
            mangle_closure(program, *closure->closure, name);
        closure->symbol = object.define_function(name, false);
    }
    /* (reference.attributes.codegen.target_feature.closures: it has what the
       function around it has) */
    if (closure->closure->in)
        allow_features(closure->symbol,
                       closure->closure->in->function->features);
    if (!closure->closure->in)
        pending_closures.push_back(closure);
    return closure->symbol;
}

/* a constructor's address is one, wherever it is named (`Some as usize`) */
Type *CrateLowering::pointed_constructor(Type *closure)
{
    Variant *of = closure->closure->expression->left->variant;
    if (!of)
        return closure;
    const Type *made = program.types.erase(closure->closure->result);
    for (Type *one = of->pointed; one; one = one->closure->next_pointed)
        if (program.types.erase(one->closure->result) == made)
            return one;
    closure->closure->next_pointed = of->pointed;
    of->pointed = closure;
    return closure;
}

Symbol CrateLowering::pointed_closure_symbol(Type *closure)
{
    if (closure->closure->expression->is_constructor)
        closure = pointed_constructor(closure);
    const Symbol own = closure_symbol(closure);
    if (!program.is_tracked_closure(*closure))
        return own;
    if (closure->tracked_symbol)
        return closure->tracked_symbol;
    const vir::ContextScope inner;
    closure->tracked_symbol = private_function(".Luntracked.%u");
    lower_body(closure, closure->tracked_symbol, Role::Pointed,
               program.closure_signature(closure),
               closure->closure->expression->at);
    return closure->tracked_symbol;
}

/* the crate's tests, by their names, which these are: a::b::f */
void CrateLowering::find_tests(OwnedArray<Function *> &out)
{
    for (Function *f : program.unit.functions)
        if (f->test)
            out.push_back(f);
    OwnedArray<char> x, y;
    std::sort(out.data(), out.data() + out.size(),
              [&](const Function *a, const Function *b) {
                  x.clear();
                  y.clear();
                  name_test(*a, x);
                  name_test(*b, y);
                  return std::string_view(x.data(), x.size()) <
                         std::string_view(y.data(), y.size());
              });
}

void CrateLowering::name_test(const Function &f, OwnedArray<char> &out) const
{
    OwnedArray<Name> path;
    path.push_back(f.name);
    for (const Module *m = f.module; m->parent; m = m->parent)
        path.push_back(m->name);
    for (size_t i = path.size(); i-- > 0;) {
        program.types.write(out, path[i]);
        if (i)
            for (const char c : {':', ':'})
                out.push_back(c);
    }
}

/* the arguments of __add_test */
struct TestCall {
    TestCall(FunctionBuilder &builder, ObjectUnit &of) : b(builder), object(of)
    {
    }
    void address(Symbol symbol)
    {
        signature.parameter(Scalar::Ptr, false);
        given.push_back(b.symbol_address(symbol));
    }
    void text(List<uint8_t> t)
    {
        address(object.string(t));
        signature.parameter(Scalar::U64, false);
        given.push_back(
            b.integer(vir::Type::I64, static_cast<int64_t>(t.count)));
    }
    void flag(bool holds)
    {
        signature.parameter(Scalar::Bool, false);
        given.push_back(
            b.to_piece(b.integer(vir::Type::I32, holds), Scalar::Bool));
    }

    FunctionBuilder &b;
    ObjectUnit &object;
    Signature signature;
    OwnedArray<Value> given;
};

void CrateLowering::list_test(FunctionBuilder &b, Function &f)
{
    Unit &unit = program.unit;
    if (!may_be_test(unit, f))
        return;
    Type *definition = program.types.definition(&f, {});
    Type *returned = program.lowered_signature(definition).result;
    if (f.test->panics && !returned->is_unit()) {
        unit.error(f.at, nullptr,
                   "functions using `#[should_panic]` must return `()`");
        return;
    }
    Function *call = program.prelude_function("__call_plain_test");
    List<Type *> arguments;
    if (!returned->is_unit()) {
        const Definitions *d = nullptr;
        if (unit.standard)
            d = unit.definitions(unit.standard, unit.intern("__call_test"));
        if (!d) {
            unit.unsupported(f.at, "a test that returns a value");
            return;
        }
        call = d->function;
        arguments = {.items = &returned, .count = 1};
        Unmet missing;
        if (program.fails(call->generics, 0,
                          {.inner = call->generics,
                           .arguments = arguments,
                           .module = call->module},
                          missing)) {
            Spelled spelled(program.types, returned);
            unit.error(f.at, "E0277", "a test has invalid return type `%s`",
                       spelled.c_str());
            return;
        }
    }
    OwnedArray<char> name;
    name_test(f, name);
    OwnedArray<uint8_t> bytes;
    for (const char c : name)
        bytes.push_back(static_cast<uint8_t>(c));
    TestCall adds(b, object);
    adds.text(unit.pool.list(bytes));
    const Place at = unit.place_of(f.at);
    std::array<char, 1024> place{};
    snprintf(place.data(), place.size(), "%s:%u:%u",
             unit.path_in_program(*at.source), at.line, at.column);
    bytes.clear();
    for (size_t i = 0; place[i]; i++)
        bytes.push_back(static_cast<uint8_t>(place[i]));
    adds.text(unit.pool.list(bytes));
    for (Type *t : {program.types.definition(call, arguments), definition}) {
        adds.address(function_symbol(t));
    }
    adds.flag(f.test->panics);
    adds.text(f.test->expected);
    adds.flag(f.test->is_ignored);
    adds.text(f.test->reason);
    b.call(b.symbol_address(function_symbol(program.types.definition(
               program.prelude_function("__add_test"), {}))),
           adds.signature, adds.given.data(), adds.given.size(), Scalar::I32,
           false);
}

/* C's main tells testing.cpp's functions of each test */
void CrateLowering::list_tests(FunctionBuilder &b,
                               const OwnedArray<Function *> &tests, Value count,
                               Value texts)
{
    const std::array<Value, 4> given{
        b.integer(vir::Type::I64, static_cast<int64_t>(tests.size())),
        b.convert(b.from_piece(count, Scalar::I32), Scalar::I32, Scalar::I64),
        texts,
        b.to_piece(b.integer(vir::Type::I32, program.unit.has_newer_library),
                   Scalar::Bool)};
    Signature begins;
    for (const Scalar s : {Scalar::U64, Scalar::U64, Scalar::Ptr, Scalar::Bool})
        begins.parameter(s, false);
    b.call(b.symbol_address(function_symbol(program.types.definition(
               program.prelude_function("__tests_begin"), {}))),
           begins, given.data(), given.size(), Scalar::I32, false);
    for (Function *f : tests)
        list_test(b, *f);
}

/* C's main, which calls the crate's: int main(void) */
void CrateLowering::lower_main()
{
    Unit &unit = program.unit;
    if (unit.is_library && !unit.is_test)
        return;
    Function *main = nullptr;
    OwnedArray<Function *> tests;
    if (unit.is_test) {
        if (object.is_windows()) {
            unit.error({.at = unit.sources[unit.main_source].base}, nullptr,
                       "--test is not supported for this target");
            return;
        }
        find_tests(tests);
        main = program.prelude_function("__run_tests");
        const Definitions *d = nullptr;
        if (unit.test_runner)
            d = unit.definitions(unit.root, unit.intern("__run_cases"));
        if (d) {
            main = d->function;
            for (const Function *f : tests)
                unit.unsupported(f->at, "`#[test]` with a `#![test_runner]`");
        }
    } else if (unit.main) {
        main = unit.main;
    } else if (const Definitions *d =
                   unit.definitions(unit.root, unit.intern("main"))) {
        main = d->function;
    }
    if (!main) {
        if (!unit.no_main)
            unit.error(unit.ends, "E0601",
                       "`main` function not found in crate");
        return;
    }
    if (!unit.is_test && (unit.no_main || main->link_name))
        return;
    if (main->features)
        unit.error(main->at, nullptr,
                   "the `main` function is not allowed to have "
                   "`#[target_feature]`");
    if (!main->generics.empty()) {
        unit.error(main->at, "E0131",
                   "`main` function is not allowed to have generic parameters");
        return;
    }
    if (main->generics.lifetimes.count && main->result) {
        unit.error(main->at, "E0131",
                   "`main` function return type is not allowed to have generic "
                   "parameters");
        return;
    }
    if (!main->parameters.empty()) {
        unit.error(main->at, "E0580", "`main` function has wrong type");
        return;
    }
    Type *definition = program.types.definition(main, {});
    Type *returned = program.lowered_signature(definition).result;
    /* std's own, where its files are read */
    Function *start = nullptr;
    if (unit.standard)
        if (const Definitions *d =
                unit.definitions(unit.standard, unit.intern("__start")))
            start = d->function;
    if (!start && !returned->is_unit()) {
        unit.unsupported(main->at, "a `main` that returns a value");
        return;
    }
    Symbol entered{};
    if (start) {
        const List<Type *> arguments{.items = &returned, .count = 1};
        Unmet missing;
        if (program.fails(start->generics, 0,
                          {.inner = start->generics,
                           .arguments = arguments,
                           .module = start->module},
                          missing)) {
            Spelled spelled(program.types, returned);
            unit.error(main->at, "E0277", "`main` has invalid return type `%s`",
                       spelled.c_str());
            return;
        }
        entered = function_symbol(program.types.definition(start, arguments));
    }
    Symbol called = function_symbol(definition);
    OwnedArray<char> name;
    for (const char *c = "main"; *c; c++)
        name.push_back(*c);
    Symbol symbol = object.define_function(name, true);
    vir::Function built{};
    Signature signature, of_called;
    if (start || unit.is_test)
        for (Scalar s : {Scalar::I32, Scalar::Ptr})
            signature.parameter(s, false);
    signature.result(Scalar::I32);
    FunctionBuilder b(&built, object.target(), symbol, signature,
                      object.is_windows());
    if (object.is_windows())
        of_called.microsoft();
    Value code, count, texts;
    if (start || unit.is_test) {
        count = b.parameter(0, Scalar::I32);
        texts = b.parameter(1, Scalar::Ptr);
    }
    if (unit.is_test)
        list_tests(b, tests, count, texts);
    if (start) {
        for (Scalar s : {Scalar::Ptr, Scalar::I64, Scalar::Ptr})
            of_called.parameter(s, false);
        of_called.result(Scalar::I64);
        const std::array<Value, 3> given{
            b.symbol_address(called),
            b.convert(b.from_piece(count, Scalar::I32), Scalar::I32,
                      Scalar::I64),
            texts};
        code = b.convert(
            b.from_piece(b.call(b.symbol_address(entered), of_called,
                                given.data(), given.size(), Scalar::I64, true),
                         Scalar::I64),
            Scalar::I64, Scalar::I32);
    } else {
        b.call(b.symbol_address(called), of_called, Scalar::I32, false);
        code = b.integer(vir::Type::I32, 0);
    }
    b.return_value(b.to_piece(code, Scalar::I32));
    if (!b.finish())
        VBUG("main could not be built");
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    object.function_body(symbol, built, named);
}

/* the function to make next; null: there is none.  Once there is an error only
   what else may be wrong is of interest: the library's stay, for a constant
   that calls one */
Type *CrateLowering::next_pending()
{
    size_t n = pending.size();
    if (program.unit.errors)
        while (n && pending[n - 1]->function->module->in_core)
            n--;
    if (!n)
        return nullptr;
    Type *next = pending[n - 1];
    for (; n < pending.size(); n++)
        pending[n - 1] = pending[n];
    pending.pop_back();
    return next;
}

/* a function without parameters is made whether it is called or not */
void CrateLowering::make_later(Function &f)
{
    Type *definition = program.types.definition(&f, {});
    if (!checker.is_impossible(program.environment_of(definition), true))
        called_symbol(definition);
}

/* one of a crate's object, in which nobody could call it */
static bool is_left_to_users(const Unit &unit, const Function &f)
{
    return unit.made_part == MadePart::OneCrate && unit.is_built &&
           !f.link_name && (is_copied(f) || !f.module->is_compiled(unit.root));
}

static bool is_made_by_library(const Function &f)
{
    return f.module->in_core && f.body && !f.body->refused &&
           f.generics.empty() && !is_copied(f);
}

/* -Zbuild-library: what the library's crates make once */
void CrateLowering::make_library()
{
    const Unit &unit = program.unit;
    for (size_t n = unit.functions.size(); n-- > 0;)
        if (is_made_by_library(*unit.functions[n]))
            make_later(*unit.functions[n]);
    for (size_t n = unit.impls.size(); n-- > 0;)
        if (unit.impls[n]->generics.empty() &&
            (unit.impls[n]->trait || !unit.impls[n]->trait_path))
            for (Function *f : unit.impls[n]->functions)
                if (is_made_by_library(*f))
                    make_later(*f);
}

/* each has a value, used or not */
void CrateLowering::evaluate_constants()
{
    const Unit &unit = program.unit;
    for (Constant *c : unit.constants)
        if (c->module->is_compiled(unit.root) && !c->function && !c->is_refused)
            evaluate(*c);
    for (const Impl *i : unit.impls)
        for (Constant *c : i->constants)
            if (i->module->is_compiled(unit.root) && i->generics.empty() &&
                c->function->generics.empty() && !c->is_refused)
                evaluate(*c);
}

/* (a body with an error keeps types that were not found) */
void CrateLowering::forget_open()
{
    if (!program.unit.failures() && program.kept_questions.empty())
        program.types.forget_open();
}

/* f is made without a call: it is of this crate, or has a name for all */
static bool is_made_unused(const Unit &unit, const Function &f)
{
    return !f.module->in_core && f.body && f.generics.empty() &&
           (f.module->is_compiled(unit.root) || f.link_name) &&
           !is_left_to_users(unit, f);
}

bool CrateLowering::run()
{
    Unit &unit = program.unit;
    check_lifetimes(program);
    for (Impl *i : unit.impls) {
        forget_open();
        if (i->module->is_compiled(unit.root) && i->trait) {
            const uint32_t failures = unit.failures(), errors = unit.errors;
            static_cast<void>(checker.open_impl(*i));
            i->is_wrong = unit.failures() != failures;
            i->is_unsaid = i->is_wrong && unit.errors == errors;
        }
    }
    for (Impl *i : unit.impls) {
        forget_open();
        if (i->module->is_compiled(unit.root) && i->trait && !i->is_wrong)
            checker.check_coherence(*i);
    }
    for (Impl *i : unit.impls)
        if (i->module->is_compiled(unit.root) && i->trait)
            checker.check_replaced(*i);
        else if (i->module->is_compiled(unit.root) && !i->trait_path)
            checker.check_duplicates(*i);
    for (Impl *i : unit.refusals)
        if (i->module->is_compiled(unit.root) && i->trait && !i->is_reserved)
            checker.check_coherence(*i);
    for (Impl *i : unit.impls) {
        forget_open();
        if (i->module->is_compiled(unit.root) &&
            (i->is_unsaid || !(i->trait && i->trait->is_incoherent))) {
            checker.check_header(*i);
            checker.check_all_given(i);
            if (!i->trait || i->is_wrong || checker.check_endless(*i))
                checker.check_impl(*i);
        } else if (i->module->is_compiled(unit.root) && !i->is_wrong) {
            checker.check_parameters_used(*i);
        }
    }
    unit.is_over = unit.is_over || checker.is_ending;
    for (const Alias *a : unit.aliases)
        if (a->module->is_compiled(unit.root) && a->type) {
            const uint32_t errors = unit.errors;
            checker.check_alias(*a);
            /* (an `impl A` has them all) */
            if (unit.errors == errors && !a->opaque)
                check_alias_used(unit, *a);
        }
    program.wants_shapes = true;
    for (Adt *a : unit.adts)
        if (a->module->is_compiled(unit.root) && a->generics.empty()) {
            Type *t = program.types.adt(a, {});
            if (!checker.is_impossible(
                    {.outer = a->generics, .self = t, .module = a->module},
                    true))
                program.layout_of(t);
        }
    program.wants_shapes = false;
    for (Adt *a : unit.adts)
        if (a->module->is_compiled(unit.root)) {
            const uint32_t errors = unit.errors;
            checker.check_fields(*a);
            if (unit.errors == errors)
                check_generics_used(unit, *a);
            if (a->dumps_variances)
                dump_variances(unit, *a);
            checker.check_derives(*a);
            if (a->is_union)
                checker.check_union(*a);
        }
    for (const Impl *i : unit.impls)
        for (Function *f : i->functions) {
            forget_open();
            if (i->module->is_compiled(unit.root)) {
                checker.check_generics(f->generics, *f->module);
                checker.check_signature(*f);
            }
        }
    for (Function *f : unit.functions) {
        forget_open();
        if (f->module->is_compiled(unit.root)) {
            checker.check_generics(f->generics, *f->module);
            checker.check_signature(*f);
        }
    }
    for (Trait *t : unit.traits) {
        if (!t->module->is_compiled(unit.root))
            continue;
        checker.check_trait(*t);
        checker.check_constness(t->generics);
        checker.check_constness(t->supertraits);
        for (Function *f : t->functions) {
            checker.check_constness(f->generics);
            checker.check_signature(*f);
        }
    }
    checker.check_implementables();
    for (const Alias *a : unit.aliases)
        if (a->type && a->generics.empty())
            checker.check_foreign_pointers(a->type, {.module = a->module});
    is_sound = !unit.errors;
    for (Constant *c : unit.constants)
        if (c->module->is_compiled(unit.root) && !c->function) {
            checker.check_static(*c);
            program.has_refused_size = false;
            program.works_on_constant = true;
            program.require_layout(program.constant_type(*c), c->at);
            checker.check_constant(*c);
        }
    for (const Impl *i : unit.impls)
        for (Constant *c : i->constants)
            if (i->module->is_compiled(unit.root) && i->generics.empty() &&
                c->function->generics.empty()) {
                program.has_refused_size = false;
                program.works_on_constant = true;
                program.require_layout(program.constant_type(*c), c->at);
                checker.check_constant(*c);
            }
    is_sound = !unit.errors;
    if (is_sound) {
        evaluate_constants();
        if (unit.is_built)
            check_symbols();
    }
    /* (the last is made first: errors come in the source's order) */
    for (size_t n = unit.impls.size(); n-- > 0;) {
        const Impl &i = *unit.impls[n];
        for (Function *f : i.functions)
            if (is_made_unused(unit, *f) && i.generics.empty())
                make_later(*f);
    }
    for (size_t n = unit.functions.size(); n-- > 0;) {
        Function *f = unit.functions[n];
        if (is_made_unused(unit, *f))
            make_later(*f);
    }
    if (unit.made_part == MadePart::StandardLibrary)
        make_library();
    /* (each check says that it is not so) */
    program.is_erased = true;
    lower_main();
    for (Constant *c : unit.constants)
        if (is_sound && !c->module->in_core && c->is_static &&
            !c->is_external &&
            (c->module->is_compiled(unit.root) || c->link_name ||
             c->placement.is_kept))
            static_symbol(*c);
    /* (a function made adds those it calls, the next ones made: a chain of
       instances without an end is found before all its branches are) */
    while (!is_too_deep) {
        forget_open();
        if (!pending_closures.empty()) {
            Type *c = pending_closures[pending_closures.size() - 1];
            pending_closures.pop_back();
            make_closure(c);
            continue;
        }
        if (!pending_drops.empty()) {
            Type *of = pending_drops[pending_drops.size() - 1];
            pending_drops.pop_back();
            make_drop(of);
            continue;
        }
        Type *definition = next_pending();
        if (!definition)
            break;
        make(definition, checker);
    }
    program.is_erased = false;
    if (is_too_deep)
        return false;
    const bool is_good = check_unused();
    checker.check_kept(true);
    /* (those of functions that were only checked, too) */
    if (is_good && unit.made_part == MadePart::OneCrate && unit.is_built)
        for (Constant *c : unit.constants)
            if (c->module->is_compiled(unit.root) && c->is_static &&
                !c->is_external)
                static_symbol(*c);
    return is_good && !unit.errors;
}

/* no two items with a value may ask for one symbol */
void CrateLowering::check_symbols()
{
    struct Named {
        Name symbol;
        Location at;
    };
    const Unit &unit = program.unit;
    OwnedArray<Named> all;
    for (const Constant *c : unit.constants)
        if (!c->module->in_core && c->link_name && !c->is_external &&
            !c->placement.is_weak)
            all.push_back({.symbol = c->link_name, .at = c->at});
    for (const Function *f : unit.functions)
        if (!f->module->in_core && f->link_name && f->body &&
            !f->placement.is_weak)
            all.push_back({.symbol = f->link_name, .at = f->at});
    for (const Impl *i : unit.impls)
        for (const Function *f : i->functions)
            if (!i->module->in_core && f->link_name && f->body &&
                !f->placement.is_weak)
                all.push_back({.symbol = f->link_name, .at = f->at});
    for (uint32_t n = 0; n < all.size(); n++)
        for (uint32_t before = 0; before < n; before++)
            if (all[before].symbol == all[n].symbol) {
                Location at = all[n].at;
                if (at.at < all[before].at.at)
                    at = all[before].at;
                program.unit.error(
                    at, nullptr, "symbol `%.*s` is already defined",
                    unit.length_of(all[n].symbol), unit.text_of(all[n].symbol));
                break;
            }
}

/* the generic functions nothing has made an instance of, and what a trait
   gives: they are checked as what they are for any type.  With an error before
   this, all functions that have not been checked yet.  false: there are
   errors */
bool CrateLowering::check_unused()
{
    const Unit &unit = program.unit;
    /* (a body's own items are added while it is parsed) */
    size_t functions = 0, impls = 0, traits = 0;
    while (functions < unit.functions.size()) {
        forget_open();
        check_unused(*unit.functions[functions++]);
    }
    while (impls < unit.impls.size()) {
        const Impl &i = *unit.impls[impls++];
        for (Function *f : i.functions) {
            forget_open();
            check_unused(*f);
        }
        for (const Constant *c : i.constants)
            check_unused(*c, !i.generics.empty());
    }
    while (traits < unit.traits.size()) {
        const Trait &t = *unit.traits[traits++];
        for (Function *f : t.functions) {
            forget_open();
            check_unused(*f);
        }
        for (const Constant *c : t.constants)
            check_unused(*c, true);
    }
    return !unit.errors;
}

/* one of an impl's or a trait's; the others have been evaluated */
void CrateLowering::check_unused(const Constant &c, bool is_generic)
{
    Function &f = *c.function;
    if (c.value && f.body && !c.is_refused &&
        (is_generic || !f.generics.empty()))
        check_unused(f);
}

void CrateLowering::check_unused(Function &f)
{
    if (!f.module->is_compiled(program.unit.root) || f.checked_for)
        return;
    Type *any = program.any_instance(f);
    if (f.body) {
        program.is_for_any = true;
        checker.check_function(any);
        program.is_for_any = false;
    } else {
        program.is_for_any = true;
        program.signature_of(program.with_parameters(any));
        program.is_for_any = false;
    }
    program.scope = nullptr;
}

/* those of the function that `with` has checked */
void CrateLowering::make_closures(Checker &with)
{
    for (Type *closure : with.own_closures()) {
        if (closure->closure->expression->is_unreached)
            continue;
        closure_symbol(closure);
        make_closure(closure);
    }
}

void CrateLowering::make_closure(Type *closure)
{
    if (closure->is_coroutine()) {
        program.layout_of(closure);
        return;
    }
    SignatureTypes own = program.closure_signature(closure);
    if (program.is_tracked_closure(*closure))
        own.parameters = with_location(program, own.parameters);
    lower_body(closure, closure->symbol, Role::Closure, own,
               closure->closure->expression->at);
    /* (now, while the tree is this instance's) */
    Type *once = program.once_made(closure);
    if (once == closure->closure->result)
        return;
    SignatureTypes types = own;
    types.result = once;
    program.layout_of(once);
    lower_body(closure, once_symbol(closure), Role::Once, types,
               closure->closure->expression->at);
}

Symbol CrateLowering::once_symbol(Type *closure)
{
    ClosureType &c = *closure->closure;
    if (!c.once_symbol)
        c.once_symbol = private_function(".Lonce.%u");
    return c.once_symbol;
}

/* where the call is comes behind the others */
List<Type *> with_location(Program &program, List<Type *> parameters)
{
    OwnedArray<Type *> all;
    for (Type *t : parameters)
        all.push_back(t);
    all.push_back(program.types.pointer(program.types.unit_type, false));
    return program.unit.pool.list(all);
}

/* the constants that it uses have values, or may have: one that has none is
   reported */
bool CrateLowering::has_constants(const Checker &with)
{
    bool all = true;
    for (Constant *c : with.named_constants())
        all = ready(*c) && all;
    return all;
}

void CrateLowering::make(Type *definition, Checker &with)
{
    Function &f = *definition->function;
    const Type *outer = instance;
    instance = definition;
    f.is_being_made = true;
    const bool is_good =
        with.check_function(definition) && is_sound && has_constants(with);
    if (is_good && (f.is_naked || f.is_text)) {
        write_assembly(*definition);
    } else if (is_good) {
        SignatureTypes types = program.lowered_signature(definition);
        if (definition->tracked_symbol)
            types.parameters = with_location(program, types.parameters);
        program.layout_of(types.result);
        for (Type *t : types.parameters)
            program.layout_of(t);
        if (!program.has_infinite_type) {
            lower_body(definition, body_symbol(*definition), Role::Function,
                       types, f.at);
            /* (now: the next instance's types replace those in the tree) */
            make_closures(with);
        }
    }
    f.is_being_made = false;
    instance = outer;
}

/* a function of the object's own */
Symbol CrateLowering::private_function(const char *format)
{
    std::array<char, 32> text{};
    snprintf(text.data(), text.size(), format, private_count++);
    OwnedArray<char> name;
    for (const char *c = text.data(); *c; c++)
        name.push_back(*c);
    return object.define_function(name, false);
}

/* a coroutine's function while its suspends are in it, which no pass sees */
void CrateLowering::verify_unsplit(vir::Function &built, Location at)
{
    common::Buffer found = {.p = nullptr};
    if (vir::verify(&built, nullptr, &found, 1, true))
        program.unit.error(at, nullptr, "a coroutine's VIR is not valid: %.*s",
                           static_cast<int>(found.n), found.p);
    free(found.p);
}

/* what the function of a definition, a closure or a destructor checks */
uint32_t CrateLowering::checks_in(const Type *of)
{
    if (of && of->is(Type::Kind::Closure))
        of = of->closure->in;
    if (!of || !of->is(Type::Kind::Definition))
        return 0;
    const Function &f = *of->function;
    if (f.returns_opaque() && !is_made_where_used(*of))
        return f.module->root()->checks;
    return of->checks;
}

void CrateLowering::lower_body(Type *of, Symbol symbol, Role role,
                               const SignatureTypes &types, Location at,
                               vir::CoroutineFrame *frame)
{
    Signature signature;
    if (frame)
        FunctionLowering::coroutine_signature(signature);
    else
        add_result(signature, types.result);
    for (Type *t : types.parameters)
        add_parameter(signature, t, false);
    vir::Function built{};
    FunctionBuilder b(&built, object.target(), symbol, signature,
                      object.is_windows());
    /* (a body is lowered in the middle of another) */
    const bool outer = program.meets_packed;
    program.meets_packed = false;
    const uint32_t outer_checks = checks;
    checks = checks_in(of);
    FunctionLowering lowering(*this, of, b);
    switch (role) {
    case Role::Function:
        lowering.run(types);
        break;
    case Role::Closure:
        lowering.run_closure(types);
        break;
    case Role::Callable:
        lowering.run_callable(of, types);
        break;
    case Role::Drop:
        lowering.run_drop(of);
        break;
    case Role::Untracked:
        lowering.run_untracked(of, types);
        break;
    case Role::Once:
        lowering.run_once(types);
        break;
    case Role::Pointed:
        lowering.run_pointed(of, types);
        break;
    case Role::Coroutine:
        lowering.run_coroutine();
        break;
    case Role::Resuming:
        lowering.run_resuming(of, types);
        break;
    }
    lowering.finish_unwinding();
    lowering.settle_drops();
    program.meets_packed = outer;
    checks = outer_checks;
    const bool is_whole = b.finish();
    if (is_whole && frame && object.verifies())
        verify_unsplit(built, at);
    if (!is_whole || (frame && !vir::coroutine_split(&built, *frame))) {
        program.unit.unsupported(at, "a function this large");
        return;
    }
    if (frame && program.is_assuming_layout())
        return;
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    object.function_body(symbol, built, named);
}

/* ---- values in memory ---- */

Value FunctionLowering::zero_of(Scalar s, FunctionBuilder &b)
{
    vir::Type t = codegen::gen::scalar_type(s);
    if (codegen::gen::scalar_is_float(s))
        return b.floating(t, 0);
    return b.integer(t, 0);
}

/* memory of the function's.  A coroutine keeps what is in it when it stops:
   there the memory of a block that has ended is another one's */
Value FunctionLowering::make_slot(uint64_t size, uint32_t align)
{
    if (resumption.frame.id) {
        slots.push_back(b.slot(size, align));
        return slots[slots.size() - 1];
    }
    if (!is_large(size) || is_cleaning)
        return b.slot(size, align);
    Room *best = nullptr;
    for (Room &room : rooms)
        if (room.is_free && room.size >= size && room.align >= align &&
            (!best || room.size < best->size))
            best = &room;
    if (!best) {
        rooms.push_back(
            {.address = b.slot(size, align), .size = size, .align = align});
        best = &rooms[rooms.size() - 1];
    }
    best->is_free = false;
    slots.push_back(best->address);
    return best->address;
}

/* the value in the slot at address is gone: another one may be there */
void FunctionLowering::free_room(Value address)
{
    if (keeps_rooms)
        return;
    for (Room &room : rooms) {
        if (room.address.id != address.id)
            continue;
        room.is_free = true;
        room.turn++;
    }
}

/* nothing asks for a variable after its slot is another one's */
void FunctionLowering::check_room(const Local &local) const
{
    VCHECK(!local.room || is_cleaning ||
           (rooms[local.room - 1].turn == local.turn &&
            !rooms[local.room - 1].is_free));
}

/* nothing uses what was made since there were `first` */
void FunctionLowering::end_slots(size_t first)
{
    if (!resumption.frame.id)
        return;
    for (size_t i = first; i < slots.size(); i++)
        b.end_slot(slots[i]);
}

void FunctionLowering::release_slots(size_t first)
{
    if (resumption.frame.id)
        end_slots(first);
    else
        for (size_t i = first; i < slots.size(); i++)
            free_room(slots[i]);
    slots.resize(first);
}

void FunctionLowering::release_arguments(size_t since, Type *definition,
                                         const OwnedArray<Value> &arguments,
                                         Value given)
{
    if (definition->function->intrinsic != Intrinsic::None)
        return;
    const SignatureTypes signature = program.lowered_signature(definition);
    for (uint32_t i = 0; i < signature.parameters.count; i++) {
        if (form_of(signature.parameters[i]) != Form::Memory ||
            arguments[i].id == given.id)
            continue;
        bool is_own = false;
        for (size_t at = since; at < slots.size(); at++) {
            if (slots[at].id != arguments[i].id)
                continue;
            is_own = true;
            if (resumption.frame.id)
                b.end_slot(slots[at]);
        }
        if (!is_own || resumption.frame.id)
            continue;
        free_room(arguments[i]);
        size_t kept = since;
        for (size_t at = since; at < slots.size(); at++)
            if (slots[at].id != arguments[i].id)
                slots[kept++] = slots[at];
        slots.resize(kept);
    }
}

Value FunctionLowering::slot_of(Type *t)
{
    const Layout &layout = program.layout_of(t);
    if (layout.size)
        return make_slot(layout.size, layout.align);
    /* reference.dynamically-sized: no bytes, at any address of its
       alignment but 0 */
    return b.integer(vir::Type::Ptr, layout.align);
}

/* what an access may claim of an address whose type is aligned to `natural`.
   A place in a packed type is found through that type's layout: before the
   function has asked for one, every address is aligned */
uint32_t FunctionLowering::alignment(uint32_t natural) const
{
    if (program.meets_packed)
        return 1;
    return natural;
}

Value FunctionLowering::load_scalar(Scalar s, Value address)
{
    return b.load({.address = address,
                   .scalar = s,
                   .align = alignment(codegen::gen::scalar_size(s))});
}

void FunctionLowering::store_scalar(Scalar s, Value address, Value v)
{
    b.store({.address = address,
             .scalar = s,
             .align = alignment(codegen::gen::scalar_size(s))},
            v);
}

Value FunctionLowering::load(Type *t, Value address)
{
    switch (form_of(t)) {
    case Form::Nothing:
        return {};
    case Form::Scalar:
        return load_scalar(scalar_of(*t), address);
    case Form::Memory:
        return address;
    }
    return {};
}

void FunctionLowering::store(Type *t, Value address, Value v)
{
    const Layout &layout = program.layout_of(t);
    switch (form_of(t)) {
    case Form::Nothing:
        return;
    case Form::Scalar:
        store_scalar(scalar_of(*t), address, v);
        return;
    case Form::Memory:
        if (v.id != address.id)
            b.copy(address, alignment(layout.align), v, alignment(layout.align),
                   layout.size);
        return;
    }
}

/* where whole's field is, for what is given its address: a copy, if whole is
   packed and has it where its type may not be */
Value FunctionLowering::aligned_field(Type *whole, const FieldLayout &field,
                                      Value address)
{
    address = b.offset(address, static_cast<int64_t>(field.offset));
    return aligned(field.type, address, program.layout_of(whole).packed);
}

/* the t at address, or a copy of it if it is in a packed type that has it where
   it may not be */
Value FunctionLowering::aligned(Type *t, Value address, uint32_t packed)
{
    if (!packed || program.layout_of(t).align <= packed || b.is_terminated())
        return address;
    const Value copy = slot_of(t);
    store(t, copy, load(t, address));
    return copy;
}

/* how the strictest packed type that e, a place, is in packs it; 0: none */
uint32_t FunctionLowering::packed_around(const Expression &e)
{
    uint32_t packed = 0;
    for (const Expression *at = &e;
         at->adjustment == Adjustment::None && !held_place(*at, 0);
         at = at->left) {
        if (at->kind == Expression::Kind::Field) {
            Type *whole = used_type(at->left);
            for (uint32_t i = 0; i < at->peeled; i++)
                whole = whole->element;
            const uint32_t most = program.layout_of(whole).packed;
            if (most && (!packed || most < packed))
                packed = most;
        } else if (at->kind != Expression::Kind::Index || at->callee) {
            break;
        }
        if (at->peeled)
            break;
    }
    return packed;
}

uint32_t FunctionLowering::packed_around(const Owned &place)
{
    uint32_t packed = 0;
    for (const Owned *at = &place; at->parent && at->kind == Owned::Kind::Field;
         at = at->parent) {
        const uint32_t most = program.layout_of(at->parent->type).packed;
        if (most && (!packed || most < packed))
            packed = most;
    }
    return packed;
}

/* e, a place, is borrowed (type-layout.repr.alignment.packed) */
void FunctionLowering::require_aligned(const Expression &e)
{
    const uint32_t packed = packed_around(e);
    if (!packed)
        return;
    Type *t = e.type;
    if (t->is(Type::Kind::Slice))
        t = t->element;
    if (program.unsized_tail(t) || program.layout_of(t).align <= packed)
        return;
    unit.error(e.at, "E0793",
               "reference to field of packed struct is unaligned");
}

Value FunctionLowering::spill(Type *t, Value v)
{
    if (form_of(t) == Form::Memory)
        return v;
    Value address = slot_of(t);
    store(t, address, v);
    return address;
}

Value FunctionLowering::anything(Type *t, Value into)
{
    switch (form_of(t)) {
    case Form::Nothing:
        return {};
    case Form::Scalar:
        return zero_of(scalar_of(*t), b);
    case Form::Memory:
        if (into.id)
            return into;
        return slot_of(t);
    }
    return {};
}

Value FunctionLowering::size_constant(uint64_t n)
{
    return b.integer(vir::Type::I64, static_cast<int64_t>(n));
}

Value FunctionLowering::make_fat(Value address, Value length, Value into)
{
    constexpr uint32_t word = 8;
    if (!into.id)
        into = make_slot(2 * word, word);
    store_scalar(Scalar::Ptr, into, address);
    store_scalar(Scalar::U64, b.offset(into, int64_t{word}), length);
    return into;
}

Reached FunctionLowering::open_fat(Value fat)
{
    return {.address = load_scalar(Scalar::Ptr, fat),
            .length = load_scalar(Scalar::U64, b.offset(fat, int64_t{8}))};
}

Value FunctionLowering::reference_to(const Reached &at, Value into)
{
    if (at.length.id)
        return make_fat(at.address, at.length, into);
    return at.address;
}

/* a &'static str */
Value FunctionLowering::text(List<uint8_t> s)
{
    return make_fat(b.symbol_address(crate.object.string(s)),
                    size_constant(s.count), {});
}

Value FunctionLowering::text(const char *s)
{
    OwnedArray<uint8_t> bytes;
    for (const char *c = s; *c; c++)
        bytes.push_back(static_cast<uint8_t>(*c));
    return text({.items = bytes.data(), .count = bytes.size()});
}

/* ---- the function ---- */

Value FunctionLowering::location()
{
    if (caller.id)
        return caller;
    return b.symbol_address(crate.location_symbol(current));
}

Location FunctionLowering::referring()
{
    const Trait &shared = *program.call_shared_trait;
    for (const Impl *i = shared.first_impl; i; i = i->next_of_trait) {
        if (!i->self_type ||
            i->self_type->kind != TypeSyntax::Kind::Reference ||
            i->functions.empty())
            continue;
        read_body(unit, *i->functions[0]);
        const Block *body = i->functions[0]->body;
        if (body && body->tail)
            return body->tail->at;
    }
    return shared.functions[0]->starts;
}

void FunctionLowering::run_untracked(Type *definition,
                                     const SignatureTypes &signature)
{
    OwnedArray<Value> received, given;
    receive(signature, received);
    current = definition->function->starts;
    for (uint32_t i = 0; i < signature.parameters.count; i++)
        given.push_back(load(signature.parameters[i], received[i]));
    return_value(call_function(definition, given.data(), result_address));
}

void FunctionLowering::run_pointed(Type *closure,
                                   const SignatureTypes &signature)
{
    OwnedArray<Value> received, given;
    receive(signature, received);
    current = closure->closure->expression->at;
    for (uint32_t i = 0; i < signature.parameters.count; i++)
        given.push_back(load(signature.parameters[i], received[i]));
    given.push_back(location());
    return_value(call(b.symbol_address(crate.closure_symbol(closure)),
                      with_location(program, signature.parameters),
                      signature.result, given.data(), result_address, nullptr));
}

void FunctionLowering::receive(const SignatureTypes &signature,
                               OwnedArray<Value> &out)
{
    result = signature.result;
    Form result_form = form_of(result);
    if (result_form == Form::Memory &&
        crate.passing_of(result, true).kind == Passing::Kind::Result)
        result_address = b.result_pointer();
    /* (every incoming piece is read before anything else is done) */
    OwnedArray<Value> pieces;
    uint32_t group = 0;
    for (Type *t : signature.parameters) {
        Form form = form_of(t);
        incoming.push_back({});
        if (form == Form::Nothing)
            continue;
        if (form == Form::Scalar) {
            pieces.push_back(b.parameter(group++, scalar_of(*t)));
            continue;
        }
        Passing passing = crate.passing_of(t, false);
        if (passing.kind != Passing::Kind::Registers) {
            incoming[incoming.size() - 1] = b.parameter(group, Scalar::Ptr);
            pieces.push_back(incoming[incoming.size() - 1]);
        } else
            for (uint32_t i = 0; i < passing.pieces; i++)
                pieces.push_back(
                    b.parameter_piece(group, i, passing.classes[i]));
        group++;
    }
    size_t at = 0;
    for (Type *t : signature.parameters) {
        const Form form = form_of(t);
        /* (its caller has made it for this function alone; the stack is
           aligned to 16) */
        constexpr uint32_t stack = 16;
        if (form == Form::Memory && !resumption.frame.id &&
            is_large(program.layout_of(t).size) &&
            program.layout_of(t).align <= stack &&
            crate.passing_of(t, false).kind != Passing::Kind::Registers) {
            out.push_back(pieces[at++]);
            continue;
        }
        const Value address = slot_of(t);
        if (form == Form::Scalar) {
            store(t, address, b.from_piece(pieces[at++], scalar_of(*t)));
        } else if (form == Form::Memory) {
            Passing passing = crate.passing_of(t, false);
            const Layout &layout = program.layout_of(t);
            if (passing.kind != Passing::Kind::Registers) {
                b.copy(address, layout.align, pieces[at], layout.align,
                       layout.size);
                at++;
            } else {
                b.store_pieces(passing, address, layout.align,
                               pieces.data() + at);
                at += passing.pieces;
            }
        }
        out.push_back(address);
    }
}

void FunctionLowering::run(const SignatureTypes &signature)
{
    const Function &f = *instance->function;
    /* (one with parameters is checked for any arguments: what those of an
       instance that runs with the program drop is not in a constant) */
    is_in_constant =
        f.is_constant && !f.module->in_core && instance->arguments.empty();
    notes_places = f.constant != nullptr;
    program.working_at = f.at;
    program.has_refused_size = false;
    aborts = !f.may_unwind();
    OwnedArray<Value> received;
    receive(signature, received);
    if (instance->tracked_symbol)
        caller = load_scalar(Scalar::Ptr, received[received.size() - 1]);
    plan_moves(nullptr, f.body);
    if (f.is_variadic)
        b.variadic();
    for (uint32_t i = 0; i < f.parameters.count; i++) {
        keep_parameter(f.parameters[i].pattern, signature.parameters[i],
                       received[i]);
        bind_owned(f.parameters[i].pattern, signature.parameters[i],
                   received[i]);
    }
    Value v = evaluate_block(f.body, result_address);
    end_scope(0);
    if (!b.is_terminated())
        return_value(v);
}

void FunctionLowering::run_constant(Expression *e, Type *called, Type *t,
                                    bool may_fail)
{
    is_in_constant = !may_fail;
    notes_places = true;
    unwinds = false;
    Value into = b.from_piece(b.parameter(0, Scalar::Ptr), Scalar::Ptr);
    Value v;
    if (e) {
        /* (what it refers to lives as long as the program) */
        extend_temporaries(e);
        plan_moves(e, nullptr);
    }
    if (e)
        v = evaluate(e, into);
    else
        v = call_function(called, nullptr, into);
    if (b.is_terminated())
        return;
    store(t, into, v);
    end_scope(0);
    b.return_void();
}

/* the captured places are in the closure, which is at from, or where that
   says */
void FunctionLowering::hold_captures(Value from)
{
    const ClosureType &c = *instance->closure;
    const bool is_coroutine = c.coroutine != Coroutine::None;
    List<FieldLayout> fields = c.placed;
    if (!is_coroutine)
        fields = program.layout_of(instance).variants[0];
    /* (they go as a value's fields do, the first first) */
    for (uint32_t i = c.captures.count; i-- > 0;) {
        Value at = b.offset(from, static_cast<int64_t>(fields[i].offset));
        Local &held = *c.captures[i].held;
        Reached place{.address = at};
        if (c.captures[i].is_reference && program.unsized_tail(held.type))
            place = open_fat(load(c.captures[i].type, at));
        else if (c.captures[i].is_reference)
            place.address = load_scalar(Scalar::Ptr, at);
        held.slot = place.address;
        held.length = place.length;
        held.slot_of = self;
        held.room = 0;
        /* (one that is called once has them; what calls it knows) */
        if ((c.use == Use::Move || is_coroutine || makes_once) &&
            !c.captures[i].is_reference)
            own_local(&held, true);
    }
}

void FunctionLowering::run_closure(const SignatureTypes &signature)
{
    const ClosureType &c = *instance->closure;
    OwnedArray<Value> received;
    receive(signature, received);
    if (program.is_tracked_closure(*instance))
        caller = load_scalar(Scalar::Ptr, received[received.size() - 1]);
    captured = &c.captures;
    plan_moves(c.expression->left, nullptr);
    uint32_t first = 0;
    if (!c.captures.empty()) {
        hold_captures(load_scalar(Scalar::Ptr, received[0]));
        first = 1;
    }
    for (uint32_t i = 0; i < c.parameters.count; i++) {
        keep_parameter(c.expression->more().parameters[i].pattern,
                       c.parameters[i], received[first + i]);
        bind_owned(c.expression->more().parameters[i].pattern, c.parameters[i],
                   received[first + i]);
    }
    Value v = evaluate(c.expression->left, result_address);
    end_scope(0);
    if (!b.is_terminated())
        return_value(v);
}

} // namespace rust

} // extern "C++"
