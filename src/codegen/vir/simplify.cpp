/* What the simplifier on VIR (vir/pass/simplify.cpp) asks the compiler: vir::SimplifyHost. */
module;

#include <array>
#include <bit>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen
{

/* symbol index may be the C library's function of its name: not static, no asm label, no
   -fno-builtin */
static bool virbuild_symbol_is_library(const CodegenUnit *unit,
                                       const cc::Unit *c, uint32_t index)
{
    const SymbolInfo y = SymbolInfo::of(c, index, false);

    uint64_t disabled = 0;
    for (auto disabled_builtin : unit->options->disabled_builtins)
        disabled |= disabled_builtin;
    return y.kind == cc::AstSymbolKind::Function && y.name_id &&
           y.storage != cc::AstStorageClass::Static &&
           (y.flags & cc::AstSymbolFlagGlobal) &&
           !codegen_symbol_attributes(c, index)->asmname &&
           !unit->options->no_builtin && !disabled;
}

/* the function that math-calls computes for a call of symbol index, NULL if none.  The name means
   the library's also where the unit defines it, as clang, but for sqrt */
const vir::MathFunction *codegen_math_function(const CodegenUnit *unit,
                                               const cc::Unit *c,
                                               uint32_t index)
{
    const SymbolInfo y = SymbolInfo::of(c, index, false);
    if (!y.name_id)
        return nullptr;
    const port::Vident &spelled = port::intern_ents[y.name_id];
    const vir::MathFunction *m =
        vir::math_function_find(spelled.s, spelled.len);
    if (!m || !virbuild_symbol_is_library(unit, c, index) ||
        (m->operation == vir::MathFunction::Operation::SquareRoot &&
         ((y.flags & cc::AstSymbolFlagDefined) || y.body)))
        return nullptr;
    return m;
}

/* the C library function a call's callee names, None if it may be the
 * program's own (static, an asm label, -fno-builtin, mostly also defined here) */
static vir::LibraryFunction virbuild_library_callee(const CodegenContext *e,
                                                    const vir::Insn *fn)
{
    const cc::Unit *c = e->compile_context;

    if (fn->op != vir::Op::Symaddr || fn->b || fn->c)
        return vir::LibraryFunction::None;
    const uint32_t index = reference_index(fn->a);

    if (reference_kind(fn->a) == CodegenReferenceName) {
        /* (behind those, the functions that the compiler calls by itself) */
        const char *name = codegen::gen::runtime_name(fn->a);
        if (!name)
            name = cc::builtin_name_get(index);

        if (!strncmp(name, "__builtin_", 10))
            name += 10;
        return vir::library_function_find(name, strlen(name));
    }
    if (reference_kind(fn->a) != CodegenReferenceSymbol)
        return vir::LibraryFunction::None;
    const SymbolInfo y = SymbolInfo::of(c, index, false);

    if (const vir::MathFunction *m = codegen_math_function(e->unit, c, index))
        return m->function;
    /* (C's builtins, which name the run-time library's: library-function.cpp) */
    if (codegen_identifier_is(y.name_id, "__builtin_powi"))
        return vir::LibraryFunction::Powi;
    if (codegen_identifier_is(y.name_id, "__builtin_powif"))
        return vir::LibraryFunction::Powif;
    /* (a definition in this unit is what runs after inlining, as clang) */
    if ((y.flags & cc::AstSymbolFlagDefined) || y.body ||
        !virbuild_symbol_is_library(e->unit, c, index))
        return vir::LibraryFunction::None;
    const port::Vident &spelled = port::intern_ents[y.name_id];
    return vir::library_function_find(spelled.s, spelled.len);
}

/* ---- what the simplifier on VIR asks the compiler (vir::SimplifyHost) ---- */

/* the symbol fn names is memcmp, declared int memcmp(const void *, const void *, size_t) and
   the C library's (not defined here, static, an asm label, -fno-builtin) */
static bool virbuild_memcmp_callee(CodegenContext *e, const vir::Insn *fn)
{
    cc::Unit *c = e->compile_context;

    if (fn->op != vir::Op::Symaddr ||
        reference_kind(fn->a) != CodegenReferenceSymbol || fn->b || fn->c)
        return false;
    uint32_t symid = reference_index(fn->a);
    SymbolInfo y = SymbolInfo::of(c, symid, false);
    if (!codegen_identifier_is(y.name_id, "memcmp") ||
        y.kind != cc::AstSymbolKind::Function || y.has_body ||
        y.storage == cc::AstStorageClass::Static ||
        !(y.flags & cc::AstSymbolFlagGlobal) ||
        codegen_symbol_attributes(c, symid)->asmname ||
        e->unit->options->no_builtin)
        return false;
    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return false;
    const cc::Ctype *ft = ast_type(c, y.type);
    auto size_kind = cc::AstTypeKind::UnsignedLong;

    if (target_is_windows(c))
        size_kind = cc::AstTypeKind::UnsignedLongLong;
    return ft->kind == cc::AstTypeKind::Function && ft->n == 3 &&
           !(ft->flags &
             (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) &&
           ast_type_kind(c, ft->base) == cc::AstTypeKind::Int &&
           codegen_type_is_pointer(c, c->types.params[ft->aux]) &&
           codegen_type_is_pointer(c, c->types.params[ft->aux + 1]) &&
           ast_type_kind(c, ast_type(c, c->types.params[ft->aux])->base) ==
               cc::AstTypeKind::Void &&
           ast_type_kind(c, ast_type(c, c->types.params[ft->aux + 1])->base) ==
               cc::AstTypeKind::Void &&
           ast_type_kind(c, c->types.params[ft->aux + 2]) == size_kind;
}

static vir::LibraryFunction virbuild_host_library_function(const void *host,
                                                           const vir::Insn *fn)
{
    auto *e = static_cast<CodegenContext *>(const_cast<void *>(host));

    if (fn->op != vir::Op::Symaddr || fn->b || fn->c)
        return vir::LibraryFunction::None;
    CodegenContext::KnownLibraryFunction &known =
        e->known_library_functions[fn->a % e->known_library_functions.size()];
    if (known.reference != fn->a + 1) {
        known.function = virbuild_memcmp_callee(e, fn)
                             ? vir::LibraryFunction::Memcmp
                             : virbuild_library_callee(e, fn);
        known.reference = fn->a + 1;
    }
    return known.function;
}

static bool virbuild_host_named_memcmp(const void *host, const vir::Insn *fn)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    return fn->op == vir::Op::Symaddr &&
           reference_kind(fn->a) == CodegenReferenceSymbol &&
           codegen_identifier_is(
               SymbolInfo::of(e->compile_context, reference_index(fn->a), false)
                   .name_id,
               "memcmp");
}

static const char *
virbuild_host_string_bytes(const void *host, uint32_t reference, uint64_t *size)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    if (reference_kind(reference) != CodegenReferenceString)
        return nullptr;
    const Cstr *str = &e->compile_context->strs[reference_index(reference)];

    if (str->esz != 1)
        return nullptr;
    *size = str->n;
    return str->s;
}

/* the C library's functions that read their arguments' strings and write nothing */
static constexpr auto reading_library_functions = std::to_array<const char *>(
    {"strlen", "strnlen", "strcmp", "strncmp", "memcmp", "bcmp", "memchr",
     "memrchr", "strchr", "strrchr", "strstr", "strspn", "strcspn", "strpbrk",
     "wcslen", "wcscmp", "wcschr", "wmemchr", "wmemcmp"});

/* the call's flag for a callee that only reads memory, or not even that, and returns: said by its
   attributes, or known of the C library's; 0 otherwise */
static uint16_t virbuild_call_purity(const CodegenContext *e,
                                     const vir::Insn *callee)
{
    const cc::Unit *c = e->compile_context;

    if (callee->op != vir::Op::Symaddr || callee->b || callee->c ||
        reference_kind(callee->a) != CodegenReferenceSymbol)
        return 0;
    const uint32_t index = reference_index(callee->a);
    const SymbolInfo y = SymbolInfo::of(c, index, false);
    if (y.kind != cc::AstSymbolKind::Function)
        return 0;
    if (y.attributes->pure == 2)
        return vir::VirInsnFlagCallConst;
    if (y.attributes->pure)
        return vir::VirInsnFlagCallPure;
    if ((y.flags & cc::AstSymbolFlagDefined) || y.body ||
        !virbuild_symbol_is_library(e->unit, c, index))
        return 0;
    for (const char *name : reading_library_functions)
        if (codegen_identifier_is_equal(y.name_id, name, strlen(name)))
            return vir::VirInsnFlagCallPure;
    return 0;
}

/* the callee writes its result, or reads or changes an argument, in memory of the caller's: for
   that call no function is pure (as clang's, whose attribute goes with an indirect value) */
static bool virbuild_call_passes_memory(const vir::Function *f,
                                        const vir::Insn &call)
{
    const uint32_t *signature = &f->extra[call.b];
    const uint32_t count = vir::signature_group_count(signature[0]);

    /* (the result's group, then each argument's) */
    for (uint32_t i = 0; i <= count; i++) {
        const uint32_t kind = vir::group_kind(signature[1 + 2 * i]);
        if (kind == vir::VirGroupSret || kind == vir::VirGroupMem)
            return true;
    }
    return false;
}

void virbuild_calls_note_purity(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        if (vir::op_is_call(in.op) &&
            !(in.flags &
              (vir::VirInsnFlagCallPure | vir::VirInsnFlagCallConst)) &&
            !virbuild_call_passes_memory(f, in))
            in.flags |= virbuild_call_purity(e, &f->insns[in.a]);
    }
}

static bool virbuild_host_returns_twice(const void *host,
                                        const vir::Insn *callee)
{
    return virbuild_call_returns_twice(
        static_cast<CodegenContext *>(const_cast<void *>(host)), callee);
}

/* the bytes of the scalar global a symaddr names (0: not a scalar variable: an array or record
   may be declared with a size its definition does not have) */
/* vir::PassContext::symbol_size */
uint64_t virbuild_symbol_size(const void *data, uint32_t ref)
{
    const auto *c = static_cast<const cc::Unit *>(data);

    if (reference_kind(ref) != CodegenReferenceSymbol)
        return 0;
    SymbolInfo y = SymbolInfo::of(c, reference_index(ref), false);
    if (y.kind != cc::AstSymbolKind::Variable ||
        codegen_type_is_aggregate(c, y.type))
        return 0;
    return codegen_type_size(c, y.type);
}

static uint64_t virbuild_host_symbol_size(const void *host, uint32_t reference)
{
    return virbuild_symbol_size(
        static_cast<const CodegenContext *>(host)->compile_context, reference);
}

/* vir::SimplifyHost::object_size: of a definition that no other replaces.  One elsewhere has as many bytes as its
   declaration says at least, as LLVM has it */
static bool virbuild_host_object_size(const void *host, uint32_t reference,
                                      bool least, uint64_t *size)
{
    const auto *e = static_cast<const CodegenContext *>(host);
    const cc::Unit *c = e->compile_context;

    if (reference_kind(reference) == CodegenReferenceString) {
        const Cstr *str = &c->strs[reference_index(reference)];
        *size = uint64_t{str->n} * str->esz;
        return true;
    }
    if (reference_kind(reference) != CodegenReferenceSymbol)
        return false;
    const SymbolInfo y = SymbolInfo::of(c, reference_index(reference), false);
    if (y.kind != cc::AstSymbolKind::Variable || y.attributes->alias)
        return false;
    const bool defined =
        y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative);
    if ((y.flags & cc::AstSymbolFlagWeak) || (!defined && !least))
        return false;
    *size = y.raw ? y.raw->size : codegen_type_size(c, y.type);
    return *size != 0;
}

static bool virbuild_host_symbol_owns_storage(const void *host,
                                              uint32_t reference)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    if (reference_kind(reference) != CodegenReferenceSymbol)
        return false;
    SymbolInfo y =
        SymbolInfo::of(e->compile_context, reference_index(reference), false);

    if (y.kind != cc::AstSymbolKind::Variable ||
        (y.flags & cc::AstSymbolFlagWeak) ||
        !(y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
        return false;
    return !y.attributes->alias;
}

static bool virbuild_host_function_replaceable(const void *host,
                                               uint32_t reference)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    if (reference_kind(reference) != CodegenReferenceSymbol)
        return true;
    SymbolInfo y =
        SymbolInfo::of(e->compile_context, reference_index(reference), false);
    return y.attributes->alias ||
           codegen_symbol_is_replaceable(e->compile_context, y);
}

static bool virbuild_host_constant_integers(const void *host,
                                            uint32_t reference, uint64_t first,
                                            uint64_t count,
                                            uint64_t element_size,
                                            uint64_t *out)
{
    auto *e = static_cast<CodegenContext *>(const_cast<void *>(host));

    return reference_kind(reference) == CodegenReferenceSymbol &&
           codegen_constant_integers_read(e, reference_index(reference), first,
                                          count, element_size, out);
}

/* (the C library's own memset is not a call of memset) */
static uint32_t virbuild_host_library_symbol(const void *host,
                                             vir::LibraryFunction function,
                                             bool new_call)
{
    const auto *e = static_cast<const CodegenContext *>(host);
    uint64_t disabled = 0;

    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        disabled |= disabled_builtin;
    /* (Windows x64: a new call needs the other convention's signature) */
    if (e->unit->options->no_builtin || disabled ||
        (new_call && target_is_win64(e->compile_context)))
        return vir::NO_LIBRARY_SYMBOL;
    const uint32_t name =
        SymbolInfo::of(e->compile_context, e->function_state->function_symbol,
                       false)
            .name_id;
    if (codegen_identifier_is(name, "memset") ||
        codegen_identifier_is(name, "memcpy") ||
        codegen_identifier_is(name, "memmove"))
        return vir::NO_LIBRARY_SYMBOL;
    if (function == vir::LibraryFunction::Memset)
        return fixed_reference(CodegenLibraryMemset);
    if (function == vir::LibraryFunction::Memcpy)
        return fixed_reference(CodegenLibraryMemcpy);
    if (function == vir::LibraryFunction::Memmove)
        return fixed_reference(CodegenLibraryMemmove);
    return vir::NO_LIBRARY_SYMBOL;
}

/* vir::SimplifyHost::function_unchecked */
static uint32_t virbuild_host_function_unchecked(const void *host,
                                                 uint32_t reference)
{
    const auto *e = static_cast<const CodegenContext *>(host);
    const cc::Unit *c = e->compile_context;
    const uint32_t index = reference_index(reference);
    int64_t builtin = -1;
    /* (from 0x8000000 on a name is a run-time library's: fixed_reference) */
    if (reference_kind(reference) == CodegenReferenceName &&
        index < 0x8000000u) {
        builtin = index;
    } else if (reference_kind(reference) == CodegenReferenceSymbol) {
        const SymbolInfo y = SymbolInfo::of(c, index, false);
        if (!y.name_id)
            return vir::NO_LIBRARY_SYMBOL;
        const port::Vident &spelled = port::intern_ents[y.name_id];
        if (spelled.len > 4 && !memcmp(spelled.s, "__", 2) &&
            !memcmp(spelled.s + spelled.len - 4, "_chk", 4) && !y.has_body &&
            virbuild_symbol_is_library(e->unit, c, index))
            builtin = cc::builtin_of_function(spelled.s, spelled.len);
    }
    if (builtin < 0 ||
        cc::builtin_library_kind(builtin) != cc::LibraryKind::Checked)
        return vir::NO_LIBRARY_SYMBOL;
    const int64_t unchecked = cc::builtin_unchecked(builtin);
    if (unchecked < 0)
        return vir::NO_LIBRARY_SYMBOL;
    return reference_make(CodegenReferenceName,
                          static_cast<uint32_t>(unchecked));
}

bool virbuild_is_constant_object(const cc::Unit *c, uint32_t reference)
{
    if (reference_kind(reference) != CodegenReferenceSymbol)
        return false;
    SymbolInfo y = SymbolInfo::of(c, reference_index(reference), false);
    return y.kind == cc::AstSymbolKind::Variable && y.raw &&
           !y.attributes->alias && !y.attributes->section &&
           !(y.flags & cc::AstSymbolFlagThread) &&
           !codegen_symbol_is_replaceable(const_cast<cc::Unit *>(c), y) &&
           codegen_type_is_all_const(c, y.type);
}

/* the initial value of the width bytes at offset of a static variable whose initializer is C's */
static bool virbuild_initial_value(CodegenContext *e, const SymbolInfo &y,
                                   uint64_t offset, uint32_t width,
                                   vir::ConstantData *data)
{
    cc::Unit *c = e->compile_context;
    cc::Value value{};
    cc::AstQualifiedType type = y.type;
    uint32_t initializer = y.body;

    *data = {};
    if (!codegen_initial_scalar_find(c, &type, &initializer, offset, width))
        return false;
    if (!initializer)
        return y.flags &
               (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative);
    if (!cc::eval(c, initializer, &value))
        return false;
    if (value.kind == cc::ValueKind::Integer &&
        (codegen_type_is_integer(c, type) ||
         codegen_type_is_pointer(c, type))) {
        data->value = static_cast<int64_t>(value.i);
        if (width < 8)
            data->value &= (int64_t{1} << (8 * width)) - 1;
        return true;
    }
    if (value.kind == cc::ValueKind::Float && !value.ld &&
        codegen_type_is_float(c, type)) {
        if (width == 4)
            data->value = std::bit_cast<uint32_t>(static_cast<float>(value.f));
        else
            data->value = std::bit_cast<int64_t>(value.f);
        return true;
    }
    if (value.kind != cc::ValueKind::Address || value.label ||
        !codegen_type_is_pointer(c, type))
        return false;
    if (value.str && !value.sym) {
        *data = {.is_address = true,
                 .reference =
                     reference_make(CodegenReferenceString, value.str - 1),
                 .value = static_cast<int64_t>(value.i)};
        return true;
    }
    if (!value.sym || value.str ||
        SymbolInfo::of(c, value.sym, false).kind != cc::AstSymbolKind::Variable)
        return false;
    *data = {.is_address = true,
             .reference =
                 reference_make(CodegenReferenceSymbol,
                                codegen_symbol_canonical(c, value.sym)),
             .value = static_cast<int64_t>(value.i)};
    return true;
}

/* the simplifier may ask for the bytes that reference has all through the program's run */
bool virbuild_has_known_data(const CodegenContext *e, uint32_t reference)
{
    const uint8_t *unwritten = e->unit->unwritten_statics;

    return (reference_kind(reference) == CodegenReferenceSymbol && unwritten &&
            unwritten[reference_index(reference)]) ||
           virbuild_is_constant_object(e->compile_context, reference);
}

static bool virbuild_host_constant_data(const void *host, uint32_t reference,
                                        int64_t offset, uint32_t width,
                                        vir::ConstantData *data)
{
    auto *e = static_cast<CodegenContext *>(const_cast<void *>(host));
    const cc::Unit *c = e->compile_context;

    if (!virbuild_has_known_data(e, reference) || offset < 0)
        return false;
    SymbolInfo y = SymbolInfo::of(c, reference_index(reference), false);
    if (!y.raw)
        return virbuild_initial_value(e, y, static_cast<uint64_t>(offset),
                                      width, data);
    if (static_cast<uint64_t>(offset) + width > y.raw->size)
        return false;
    const auto at = static_cast<uint32_t>(offset);
    for (const cc::RawRelocation &r :
         common::vspan(y.raw->relocations, y.raw->relocation_count)) {
        if (r.offset >= at + width || r.offset + r.size <= at)
            continue;
        if (r.offset != at || r.size != 8 || width != 8 || r.image_relative ||
            reference_kind(r.reference) != CodegenReferenceSymbol)
            return false;
        *data = {
            .is_address = true, .reference = r.reference, .value = r.addend};
        if (SymbolInfo::of(c, reference_index(r.reference), false).kind ==
            cc::AstSymbolKind::Function)
            e->callee_found = true;
        return true;
    }
    uint64_t number = 0;
    memcpy(&number, y.raw->bytes + at, width);
    *data = {.is_address = false,
             .reference = 0,
             .value = static_cast<int64_t>(number)};
    return true;
}

vir::SimplifyHost virbuild_simplify_host(CodegenContext *e)
{
    return vir::SimplifyHost{
        .host = e,
        .library_function = virbuild_host_library_function,
        .named_memcmp = virbuild_host_named_memcmp,
        .string_bytes = virbuild_host_string_bytes,
        .returns_twice = virbuild_host_returns_twice,
        .symbol_size = virbuild_host_symbol_size,
        .object_size = virbuild_host_object_size,
        .symbol_owns_storage = virbuild_host_symbol_owns_storage,
        .function_replaceable = virbuild_host_function_replaceable,
        .constant_integers = virbuild_host_constant_integers,
        .constant_data = virbuild_host_constant_data,
        .library_symbol = virbuild_host_library_symbol,
        .function_unchecked = virbuild_host_function_unchecked};
}
} // namespace codegen

} // extern "C++"
