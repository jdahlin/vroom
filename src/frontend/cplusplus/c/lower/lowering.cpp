/*
 * lowering.cpp: a function of C's: its types as the builder's scalars, its slots, and its beginning and end
 * (doc/PLAN-c-lowering.md).
 */
#include <algorithm>
#include <optional>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#include "codegen/emit.h"
#include "common/bytes.h"
#include "frontend/cplusplus/c/lower.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::gen::AliasTag;

Lowering::Lowering(Unit *tree_unit, SymbolId function_symbol,
                   vir::Target vir_target)
    : unit(tree_unit), function(function_symbol), target(vir_target),
      is_windows(pp::target_is_windows(tree_unit->o->target)),
      microsoft(tree_unit->o->target == pp::PpWin64)
{
}

void Lowering::decline(std::string_view what)
{
    if (is_declined())
        return;
    found.location = location;
    snprintf(found.text.data(), found.text.size(), "%.*s",
             static_cast<int>(what.size()), what.data());
}

void Lowering::refuse(uint32_t at, const char *format, ...)
{
    if (is_declined())
        return;
    found = {.location = at, .is_error = true};
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(found.text.data(), found.text.size(), format, arguments);
    va_end(arguments);
}

/* ---------------- types ---------------- */

const Ctype &Lowering::type_of(AstQualifiedType t) const
{
    return unit->types.ty[ast_type_index(t)];
}

const Sym &Lowering::symbol(SymbolId s) const
{
    return unit->syms[static_cast<uint32_t>(s)];
}

bool Lowering::is_pointer(AstQualifiedType t) const
{
    return type_of(t).kind == AstTypeKind::Pointer;
}

bool Lowering::is_record(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    return type.kind == AstTypeKind::Struct || type.kind == AstTypeKind::Union;
}

AstQualifiedType Lowering::value_type(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    if (type.flags & AstTypeFlagAtomic)
        return ast_qualified_type(static_cast<uint32_t>(type.n), 0);
    return t;
}

bool Lowering::is_volatile(AstQualifiedType t) const
{
    while (type_of(t).kind == AstTypeKind::Array)
        t = type_of(t).base;
    return ast_type_qualifiers(t) & AstQualifierVolatile;
}

bool Lowering::is_signed(AstQualifiedType t) const
{
    return cc_is_signed(unit, t);
}

/* none: of a type that is not one scalar here, or not yet */
std::optional<Scalar> Lowering::scalar_of(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    switch (type.kind) {
    case AstTypeKind::Bool:
        return Scalar::Bool;
    case AstTypeKind::Pointer:
        return Scalar::Ptr;
    case AstTypeKind::Float:
        return Scalar::F32;
    case AstTypeKind::Double:
        return Scalar::F64;
    case AstTypeKind::LongDouble:
        /* (Microsoft's is a double) */
        if (type.size == 8)
            return Scalar::F64;
        return {};
    case AstTypeKind::Enum:
        if (type_of(type.base).kind == AstTypeKind::Bool)
            return Scalar::Bool;
        break;
    case AstTypeKind::SveBuiltin:
        if (is_host_reference(t))
            return Scalar::Externref;
        return {};
    default:
        if (type.kind < AstTypeKind::Char ||
            type.kind > AstTypeKind::UnsignedLongLong)
            return {};
        break;
    }
    const bool has_sign = is_signed(t);
    switch (type.size) {
    case 1:
        return has_sign ? Scalar::I8 : Scalar::U8;
    case 2:
        return has_sign ? Scalar::I16 : Scalar::U16;
    case 4:
        return has_sign ? Scalar::I32 : Scalar::U32;
    case 8:
        return has_sign ? Scalar::I64 : Scalar::U64;
    default:
        return {};
    }
}

Scalar Lowering::scalar(AstQualifiedType t)
{
    const auto s = scalar_of(t);
    if (!s)
        decline("a value of this type");
    return s.value_or(Scalar::I32);
}

/* C11 6.5p7: two accesses whose tags differ are of different objects */
AliasTag Lowering::alias_tag(AstQualifiedType t) const
{
    /* (the type does not keep may_alias) */
    if (!unit->o->optimize.strict_aliasing || unit->may_alias_count ||
        is_volatile(t) || is_atomic(t))
        return AliasTag::Anything;
    const Ctype *type = &type_of(t);
    if (type->kind == AstTypeKind::Enum)
        type = &type_of(type->base);
    switch (type->kind) {
    case AstTypeKind::Bool:
        return AliasTag::Bool;
    case AstTypeKind::Short:
    case AstTypeKind::UnsignedShort:
        return AliasTag::Short;
    case AstTypeKind::Int:
    case AstTypeKind::UnsignedInt:
        return AliasTag::Int;
    case AstTypeKind::Long:
    case AstTypeKind::UnsignedLong:
        return AliasTag::Long;
    case AstTypeKind::LongLong:
    case AstTypeKind::UnsignedLongLong:
        return AliasTag::LongLong;
    case AstTypeKind::Float:
        return AliasTag::Float;
    case AstTypeKind::Double:
        return AliasTag::Double;
    case AstTypeKind::Pointer:
        return AliasTag::Pointer;
    default:
        return AliasTag::Anything;
    }
}

Value Lowering::counted(const Stride &s)
{
    if (s.counted.id)
        return s.counted;
    return b->integer(vir::Type::I64, s.bytes);
}

Lowering::Stride Lowering::stride(AstQualifiedType pointer)
{
    const AstQualifiedType of = type_of(pointer).base;
    const Ctype &element = type_of(of);
    if (is_variable_array(of))
        return {.counted = extent(of)};
    /* (GCC manual 6.24: of void and of a function, bytes) */
    if (element.kind == AstTypeKind::Void ||
        element.kind == AstTypeKind::Function)
        return {.bytes = 1};
    return {.bytes = static_cast<int64_t>(element.size)};
}

/* ---------------- symbols and slots ---------------- */

/* [impl.clang]: an array of 16 bytes or more is aligned to 16 on x86-64 and WebAssembly */
uint32_t Lowering::object_alignment(SymbolId s) const
{
    const Sym &y = symbol(s);
    const Ctype &type = type_of(y.ty);
    uint32_t align = std::max({type.align, y.align, 1U});
    if ((target == vir::Target::X8664linux || vir::target_is_wasm(target)) &&
        !y.align && type.kind == AstTypeKind::Array && type.size >= 16)
        align = std::max(align, 16U);
    return align;
}

/* the first declaration of what a block declares again */
SymbolId Lowering::canonical(SymbolId s) const
{
    auto at = static_cast<uint32_t>(s);
    while (unit->syms[at].next && unit->syms[at].depth > 0)
        at = unit->syms[at].next;
    return SymbolId{at};
}

bool Lowering::is_local(SymbolId s) const
{
    const Sym &y = symbol(s);
    return y.kind == AstSymbolKind::Variable && y.depth > 0 &&
           (y.sc == AstStorageClass::Auto ||
            y.sc == AstStorageClass::Register ||
            (y.flags & AstSymbolFlagParameter) ||
            (y.sc == AstStorageClass::None &&
             !(y.flags & AstSymbolFlagGlobal)));
}

/* [ext:gnu_global_register_variables]: declaration.cpp takes no register but the stack pointer */
bool Lowering::is_stack_pointer(SymbolId s) const
{
    const Sym &y = symbol(s);
    return y.kind == AstSymbolKind::Variable &&
           y.sc == AstStorageClass::Register && y.attrs &&
           unit->attr[y.attrs].asmname && !is_local(s);
}

uint32_t Lowering::arrays_held(AstQualifiedType t, bool is_member) const
{
    const Ctype &type = type_of(t);
    if (type.kind == AstTypeKind::Array) {
        const Ctype &element = type_of(type.base);
        const bool characters = element.size == 1 && !is_record(type.base) &&
                                element.kind != AstTypeKind::Array;
        return vir::slot_holds_array(
            type.size,
            characters || (target == vir::Target::A64Darwin && !is_member));
    }
    if (!is_record(t))
        return 0;
    uint32_t held = 0;
    for (const Field &member : unit->types.tags[type.aux].fields_range())
        held |= arrays_held(member.ty, true);
    return held;
}

Value Lowering::slot(uint64_t size, uint32_t align, uint32_t holds)
{
    const uint64_t at = valign_up(block_bytes, align);
    block_bytes = at + size;
    return b->slot(size, align, static_cast<int64_t>(at), holds);
}

Value Lowering::record_slot(AstQualifiedType t)
{
    const Ctype &type = type_of(t);
    return slot(type.size, std::max(type.align, 1U), slot_holds(t));
}

void Lowering::place_local(SymbolId s, Value at)
{
    const auto number = static_cast<uint32_t>(s);
    if (slots.empty())
        first_symbol = number;
    /* (a statement expression in a type is parsed before the variable that it is the type of) */
    for (; number < first_symbol; first_symbol--)
        slots.insert(slots.begin(), Value{});
    while (slots.size() <= number - first_symbol)
        slots.push_back({});
    slots[number - first_symbol] = at;
    /* (-O0: a variable is in memory at each statement, where a debugger reads and sets it) */
    uint32_t described = 0;
    if (unit->o->debug)
        described = number;
    const bool is_by_address = is_variable_array(symbol(s).ty);
    if (is_by_address && unit->o->opt)
        described = 0;
    b->describe(at, described, !unit->o->opt, is_by_address);
    if (described && unit->o->opt)
        in_scope.push_back(s);
}

/* the slot of s, which a jump past its declaration may have left without one; then no other slot is in its place */
Value Lowering::local(SymbolId s)
{
    const auto number = static_cast<uint32_t>(s);
    if (number < first_symbol || number - first_symbol >= slots.size() ||
        !slots[number - first_symbol].id) {
        const Ctype &type = type_of(symbol(s).ty);
        /* (an array's address) */
        if (is_variable_array(symbol(s).ty))
            place_local(s, b->slot(8, 8));
        else
            place_local(s, b->slot(type.size, object_alignment(s), INT64_MIN,
                                   slot_holds(symbol(s).ty)));
        if (is_declined())
            return {};
    }
    return slots[number - first_symbol];
}

/* ---------------- the function ---------------- */

bool Lowering::is_main() const
{
    const Sym &y = symbol(function);
    const port::Vident &name = port::intern_ents[y.name];
    return y.sc != AstStorageClass::Static &&
           std::string_view(name.s, name.len) == "main";
}

bool Lowering::run(vir::Function *built, codegen::gen::NamedBlocks &named)
{
    const Options &o = *unit->o;
    const Sym &y = symbol(function);
    const Ctype &type = type_of(y.ty);
    uint32_t asked = 0;
    if (y.attrs) {
        asked = unit->attr[y.attrs].flags;
        preserves_registers =
            unit->attr[y.attrs].preserve != AstPreserve::Nothing;
    }
    /* (its assembly finds the parameters where the caller left them, and returns) */
    const bool is_naked = asked & CcAttributeFlagNaked;
    const bool is_promoted = type.flags & AstTypeFlagNoPrototype;
    const auto body = as<BodyTree>(Tree(unit, y.body));
    const bool reads_environment = o.fp_environment ||
                                   unit->floating_environment ||
                                   (body.flags() & AstBodyFlagFenvAccess);
    contracts =
        (body.flags() & AstBodyFlagContraction) ||
        (!(body.flags() & AstBodyFlagNoContraction) && !o.no_fp_contract);
    if (target == vir::Target::X8664linux)
        contracts &= x86_feature_has(
            x86_features_get(unit, static_cast<uint32_t>(function)),
            X86_FEATURE_FMA);
    registers = registers_of(function);
    result_type = type.base;
    const bool is_void = type_of(result_type).kind == AstTypeKind::Void;
    const FunctionAbi convention = func_abi(unit, y.ty);
    const bool by_microsoft = convention == FunctionAbi::Ms;
    if (!is_void && !passed_as(result_type, true, by_microsoft, returned))
        return false;
    codegen::gen::Signature signature;
    set_convention(signature, convention);
    if (returned.is_object)
        signature.result(returned.passing);
    else if (!is_void)
        signature.result(returned.scalar);
    const bool is_variadic = type.flags & AstTypeFlagVariadic;
    if (is_variadic)
        signature.variadic();
    common::Owned<common::vector<Passed>> passed;
    for (uint32_t i = 0; i < body.parameter_count() && !is_naked; i++) {
        Passed p;
        if (!passed_as(symbol(body.parameter(i)).ty, false, by_microsoft, p))
            return false;
        /* (C11 6.5.2.2p6: without a prototype the caller promotes) */
        if (is_promoted && !p.is_object && p.scalar == Scalar::F32)
            p.scalar = Scalar::F64;
        if (is_variadic)
            pass_variadic(p);
        if (p.is_object)
            signature.parameter(p.passing);
        else
            signature.parameter(p.piece());
        passed.push_back(p);
    }
    FunctionBuilder &builder =
        b.emplace(built, target, static_cast<uint32_t>(function), signature,
                  o.target == pp::PpWin64, o.wrapv, reads_environment);
    /* (arm64's other systems: one address with its offsets beside it is shorter, by 3 KB in SQLite) */
    const bool shares_symbols = target == vir::Target::A64Linux ||
                                target == vir::Target::A64Darwin ||
                                (target == vir::Target::X8664linux && o.opt);
    if (!shares_symbols)
        builder.offsets_into_symbols(unit);
    if (is_variadic)
        builder.variadic();
    if (!is_naked && !parameters(body, passed, is_promoted))
        return false;
    for (uint32_t i = 0; i < body.parameter_count() && !is_naked; i++)
        capture_lengths(symbol(body.parameter(i)).ty);
    codegen::gen::Signature nothing;
    const Value none;
    if (is_windows && !o.microsoft_abi && is_main())
        b->call(b->symbol_address(codegen::gen::mingw_main_reference()),
                nothing, &none, 0, Scalar::I32, false);
    statement(body);
    for (const SymbolId passed_parameter : passed_on)
        for (const SymbolId s : written)
            if (s == passed_parameter)
                refuse_musttail(location,
                                "preserve_most: an argument that is not the "
                                "caller's own parameter passed on unchanged");
    if (is_declined())
        return false;
    if (!builder.is_terminated()) {
        if (is_naked)
            builder.trap();
        else
            return_zero();
    }
    finish_scopes();
    if (is_declined())
        return false;
    if (o.opt)
        builder.join_returns();
    if (!builder.finish()) {
        decline("a function past a limit of VIR");
        return false;
    }
    if (o.opt)
        builder.mark_cold_blocks();
    builder.take_named_blocks(named);
    /* (a copy of its body would have no such names) */
    named.stays = !named.references.empty() ||
                  (!(y.flags & AstSymbolFlagAlwaysInline) &&
                   ((body.flags() & AstBodyFlagFenvAccess) ||
                    locals_bytes > codegen::gen::inline_frame_max));
    named.unprotected = asked & CcAttributeFlagNoStackProtector;
    return true;
}

/* Unit::build_function */
static bool function_build(Unit *unit, uint32_t symbol, vir::Target target,
                           vir::Function *built,
                           codegen::gen::NamedBlocks *named,
                           FunctionProblem *problem)
{
    Lowering lowering(unit, SymbolId{symbol}, target);
    if (lowering.run(built, *named))
        return true;
    *problem = lowering.problem();
    return false;
}

int unit_emit(Unit *c, const Options *o)
{
    c->build_function = function_build;
    return codegen_unit_emit(c, o);
}

} // namespace cc::lower
