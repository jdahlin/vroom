/* What the simplifier on VIR (vir/pass/simplify.cpp) asks the compiler: vir::SimplifyHost. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "builder.h"
#include "simplify.h"
#include "lowering-driver.h"
#include "common/span.h"
#include <bit>
#include "common/checked-arithmetic.h"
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
    return y.kind == cc::AstSymbolFunction && y.name_id &&
           y.storage != cc::AstStorageStatic &&
           (y.flags & cc::AstSymbolFlagGlobal) &&
           !codegen_symbol_attributes(c, index)->asmname &&
           !unit->options->no_builtin && !disabled;
}

/* the function that math-calls computes for a call of symbol index, NULL if none.  The name means
   the library's also where the unit defines it, as clang, but for sqrt */
VPRIV const vir::MathFunction *codegen_math_function(const CodegenUnit *unit,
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

/* the C library function a call's callee names, NULL if it may be the
 * program's own (static, an asm label, -fno-builtin, mostly also defined here) */
static const char *virbuild_library_callee(CodegenContext *e,
                                           const vir::Insn *fn)
{
    cc::Unit *c = e->compile_context;

    if (fn->op != vir::Op::Symaddr || fn->b || fn->c)
        return nullptr;
    uint32_t index = CODEGEN_REFERENCE_INDEX(fn->a);

    if (CODEGEN_REFERENCE_KIND(fn->a) == CodegenReferenceName) {
        if (index >= 0x8000000u)
            return nullptr;
        const char *name = cc::builtin_name_get(index);

        if (!strncmp(name, "__builtin_", 10))
            name += 10;
        return name;
    }
    if (CODEGEN_REFERENCE_KIND(fn->a) != CodegenReferenceSymbol)
        return nullptr;
    SymbolInfo y = SymbolInfo::of(c, index, false);

    if (const vir::MathFunction *m = codegen_math_function(e->unit, c, index))
        return m->name;
    /* (C's builtins, which name the run-time library's: library-function.cpp) */
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "__builtin_powi"))
        return "__powidf2";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "__builtin_powif"))
        return "__powisf2";
    /* (a definition in this unit is what runs after inlining, as clang) */
    if ((y.flags & cc::AstSymbolFlagDefined) || y.body ||
        !virbuild_symbol_is_library(e->unit, c, index))
        return nullptr;
    const port::Vident &spelled = port::intern_ents[y.name_id];
    if (const vir::RoundingFunction *r =
            vir::rounding_function_find(spelled.s, spelled.len))
        return r->name;
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "strlen"))
        return "strlen";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "strcpy"))
        return "strcpy";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "strcmp"))
        return "strcmp";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "malloc"))
        return "malloc";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "memcpy"))
        return "memcpy";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "memset"))
        return "memset";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "calloc"))
        return "calloc";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "free"))
        return "free";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "pow"))
        return "pow";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "powf"))
        return "powf";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "__powidf2"))
        return "__powidf2";
    if (CODEGEN_IDENTIFIER_IS(y.name_id, "__powisf2"))
        return "__powisf2";
    return nullptr;
}

/* ---- what the simplifier on VIR asks the compiler (vir::SimplifyHost) ---- */

/* the symbol fn names is memcmp, declared int memcmp(const void *, const void *, size_t) and
   the C library's (not defined here, static, an asm label, -fno-builtin) */
static bool virbuild_memcmp_callee(CodegenContext *e, const vir::Insn *fn)
{
    cc::Unit *c = e->compile_context;

    if (fn->op != vir::Op::Symaddr ||
        CODEGEN_REFERENCE_KIND(fn->a) != CodegenReferenceSymbol || fn->b ||
        fn->c)
        return false;
    uint32_t symid = CODEGEN_REFERENCE_INDEX(fn->a);
    SymbolInfo y = SymbolInfo::of(c, symid, false);
    if (!CODEGEN_IDENTIFIER_IS(y.name_id, "memcmp") ||
        y.kind != cc::AstSymbolFunction || y.has_body ||
        y.storage == cc::AstStorageStatic ||
        !(y.flags & cc::AstSymbolFlagGlobal) ||
        codegen_symbol_attributes(c, symid)->asmname ||
        e->unit->options->no_builtin)
        return false;
    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return false;
    const cc::Ctype *ft = T(c, y.type);
    auto size_kind = cc::AstTypeUnsignedLong;

    if (CODEGEN_IS_WIN64(c))
        size_kind = cc::AstTypeUnsignedLongLong;
    return ft->kind == cc::AstTypeFunction && ft->n == 3 &&
           !(ft->flags &
             (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) &&
           KIND(c, ft->base) == cc::AstTypeInt &&
           codegen_type_is_pointer(c, c->types.params[ft->aux]) &&
           codegen_type_is_pointer(c, c->types.params[ft->aux + 1]) &&
           KIND(c, T(c, c->types.params[ft->aux])->base) == cc::AstTypeVoid &&
           KIND(c, T(c, c->types.params[ft->aux + 1])->base) ==
               cc::AstTypeVoid &&
           KIND(c, c->types.params[ft->aux + 2]) == size_kind;
}

static vir::LibraryFunction virbuild_host_library_function(const void *host,
                                                           const vir::Insn *fn)
{
    auto *e = static_cast<CodegenContext *>(const_cast<void *>(host));

    if (virbuild_memcmp_callee(e, fn))
        return vir::LibraryFunction::Memcmp;
    const char *name = virbuild_library_callee(e, fn);

    if (name && !strcmp(name, "strlen"))
        return vir::LibraryFunction::Strlen;
    if (name && !strcmp(name, "strcpy"))
        return vir::LibraryFunction::Strcpy;
    if (name && !strcmp(name, "strcmp"))
        return vir::LibraryFunction::Strcmp;
    if (name && !strcmp(name, "malloc"))
        return vir::LibraryFunction::Malloc;
    if (name && !strcmp(name, "memcpy"))
        return vir::LibraryFunction::Memcpy;
    if (name && !strcmp(name, "memset"))
        return vir::LibraryFunction::Memset;
    if (name && !strcmp(name, "calloc"))
        return vir::LibraryFunction::Calloc;
    if (name && !strcmp(name, "free"))
        return vir::LibraryFunction::Free;
    if (name && !strcmp(name, "pow"))
        return vir::LibraryFunction::Pow;
    if (name && !strcmp(name, "powf"))
        return vir::LibraryFunction::Powf;
    if (name && !strcmp(name, "__powidf2"))
        return vir::LibraryFunction::Powi;
    if (name && !strcmp(name, "__powisf2"))
        return vir::LibraryFunction::Powif;
    if (name) {
        const vir::MathFunction *m =
            vir::math_function_find(name, strlen(name));
        if (m)
            return m->function;
        const vir::RoundingFunction *r =
            vir::rounding_function_find(name, strlen(name));
        if (r)
            return r->function;
    }
    return vir::LibraryFunction::None;
}

static bool virbuild_host_named_memcmp(const void *host, const vir::Insn *fn)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    return fn->op == vir::Op::Symaddr &&
           CODEGEN_REFERENCE_KIND(fn->a) == CodegenReferenceSymbol &&
           CODEGEN_IDENTIFIER_IS(SymbolInfo::of(e->compile_context,
                                                CODEGEN_REFERENCE_INDEX(fn->a),
                                                false)
                                     .name_id,
                                 "memcmp");
}

static const char *
virbuild_host_string_bytes(const void *host, uint32_t reference, uint64_t *size)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceString)
        return nullptr;
    const Cstr *str =
        &e->compile_context->strs[CODEGEN_REFERENCE_INDEX(reference)];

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
        CODEGEN_REFERENCE_KIND(callee->a) != CodegenReferenceSymbol)
        return 0;
    const uint32_t index = CODEGEN_REFERENCE_INDEX(callee->a);
    const SymbolInfo y = SymbolInfo::of(c, index, false);
    if (y.kind != cc::AstSymbolFunction)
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
    const uint32_t count = VIR_SIGNATURE_GROUP_COUNT(signature[0]);

    /* (the result's group, then each argument's) */
    for (uint32_t i = 0; i <= count; i++) {
        const uint32_t kind = VIR_GROUP_KIND(signature[1 + 2 * i]);
        if (kind == vir::VirGroupSret || kind == vir::VirGroupMem)
            return true;
    }
    return false;
}

VPRIV void virbuild_calls_note_purity(CodegenContext *e)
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
VPRIV uint64_t virbuild_symbol_size(const void *data, uint32_t ref)
{
    const auto *c = static_cast<const cc::Unit *>(data);

    if (CODEGEN_REFERENCE_KIND(ref) != CodegenReferenceSymbol)
        return 0;
    SymbolInfo y = SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(ref), false);
    if (y.kind != cc::AstSymbolVariable || codegen_type_is_aggregate(c, y.type))
        return 0;
    return codegen_type_size(c, y.type);
}

static uint64_t virbuild_host_symbol_size(const void *host, uint32_t reference)
{
    return virbuild_symbol_size(
        static_cast<const CodegenContext *>(host)->compile_context, reference);
}

static bool virbuild_host_symbol_owns_storage(const void *host,
                                              uint32_t reference)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
        return false;
    SymbolInfo y = SymbolInfo::of(e->compile_context,
                                  CODEGEN_REFERENCE_INDEX(reference), false);

    if (y.kind != cc::AstSymbolVariable || (y.flags & cc::AstSymbolFlagWeak) ||
        !(y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
        return false;
    return !y.attributes->alias;
}

/* a weak definition may be replaced at link time, unless it is one of the one definition's
   copies (the inliner's rule) */
static bool virbuild_host_function_replaceable(const void *host,
                                               uint32_t reference)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
        return true;
    SymbolInfo y = SymbolInfo::of(e->compile_context,
                                  CODEGEN_REFERENCE_INDEX(reference), false);
    bool copies =
        y.flags & (cc::AstSymbolFlagInline | cc::AstSymbolFlagLinkonce);

    if (y.attributes->alias)
        return true;
    return (y.flags & cc::AstSymbolFlagWeak) && !copies;
}

static bool virbuild_host_constant_integers(const void *host,
                                            uint32_t reference, uint64_t first,
                                            uint64_t count,
                                            uint64_t element_size,
                                            uint64_t *out)
{
    auto *e = static_cast<CodegenContext *>(const_cast<void *>(host));

    return CODEGEN_REFERENCE_KIND(reference) == CodegenReferenceSymbol &&
           codegen_constant_integers_read(e, CODEGEN_REFERENCE_INDEX(reference),
                                          first, count, element_size, out);
}

/* (the C library's own memset is not a call of memset) */
static uint32_t virbuild_host_library_symbol(const void *host,
                                             vir::LibraryFunction function)
{
    const auto *e = static_cast<const CodegenContext *>(host);
    uint64_t disabled = 0;

    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        disabled |= disabled_builtin;
    /* (Windows x64: such a call needs the other convention's signature) */
    if (e->unit->options->no_builtin || disabled ||
        CODEGEN_IS_WIN64(e->compile_context))
        return vir::NO_LIBRARY_SYMBOL;
    const uint32_t name = SymbolInfo::of(e->compile_context,
                                         e->walk_state->function_symbol, false)
                              .name_id;
    if (CODEGEN_IDENTIFIER_IS(name, "memset") ||
        CODEGEN_IDENTIFIER_IS(name, "memcpy") ||
        CODEGEN_IDENTIFIER_IS(name, "memmove"))
        return vir::NO_LIBRARY_SYMBOL;
    if (function == vir::LibraryFunction::Memset)
        return CODEGEN_FIXED_REFERENCE(CodegenLibraryMemset);
    if (function == vir::LibraryFunction::Memcpy)
        return CODEGEN_FIXED_REFERENCE(CodegenLibraryMemcpy);
    return vir::NO_LIBRARY_SYMBOL;
}

VPRIV bool virbuild_is_constant_object(const cc::Unit *c, uint32_t reference)
{
    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
        return false;
    SymbolInfo y = SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(reference), false);
    const bool copies =
        y.flags & (cc::AstSymbolFlagInline | cc::AstSymbolFlagLinkonce);
    return y.kind == cc::AstSymbolVariable && y.raw && !y.attributes->alias &&
           !y.attributes->section && !(y.flags & cc::AstSymbolFlagThread) &&
           (!(y.flags & cc::AstSymbolFlagWeak) || copies) &&
           codegen_type_is_all_const(c, y.type);
}

/* the initial value of static variable s, an expression of C's: the whole variable */
static bool virbuild_initial_value(CodegenContext *e, const SymbolInfo &y,
                                   uint32_t width, vir::ConstantData *data)
{
    cc::Unit *c = e->compile_context;
    cc::Value value{};

    if (codegen_type_size(c, y.type) != width)
        return false;
    *data = {};
    if (!y.body)
        return y.flags &
               (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative);
    if (!cc::eval(c, y.body, &value))
        return false;
    if (value.kind == cc::CcValueInteger && !codegen_type_is_float(c, y.type)) {
        data->value = static_cast<int64_t>(value.i);
        if (width < 8)
            data->value &= (int64_t{1} << (8 * width)) - 1;
        return true;
    }
    if (value.kind == cc::CcValueFloat && !value.ld &&
        codegen_type_is_float(c, y.type)) {
        if (width == 4)
            data->value = std::bit_cast<uint32_t>(static_cast<float>(value.f));
        else
            data->value = std::bit_cast<int64_t>(value.f);
        return true;
    }
    if (value.kind != cc::CcValueAddress || !value.sym || value.str ||
        value.label || width != 8 || !codegen_type_is_pointer(c, y.type) ||
        SymbolInfo::of(c, value.sym, false).kind != cc::AstSymbolVariable)
        return false;
    *data = {.is_address = true,
             .reference =
                 CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol,
                                        codegen_symbol_canonical(c, value.sym)),
             .value = static_cast<int64_t>(value.i)};
    return true;
}

/* the simplifier may ask for the bytes that reference has all through the program's run */
VPRIV bool virbuild_has_known_data(const CodegenContext *e, uint32_t reference)
{
    const uint8_t *unwritten = e->unit->unwritten_statics;

    return (CODEGEN_REFERENCE_KIND(reference) == CodegenReferenceSymbol &&
            unwritten && unwritten[CODEGEN_REFERENCE_INDEX(reference)]) ||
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
    SymbolInfo y = SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(reference), false);
    if (!y.raw)
        return !offset && virbuild_initial_value(e, y, width, data);
    if (static_cast<uint64_t>(offset) + width > y.raw->size)
        return false;
    const auto at = static_cast<uint32_t>(offset);
    for (const cc::RawRelocation &r :
         common::vspan(y.raw->relocations, y.raw->relocation_count)) {
        if (r.offset >= at + width || r.offset + r.size <= at)
            continue;
        if (r.offset != at || r.size != 8 || width != 8 || r.image_relative ||
            CODEGEN_REFERENCE_KIND(r.reference) != CodegenReferenceSymbol)
            return false;
        *data = {
            .is_address = true, .reference = r.reference, .value = r.addend};
        if (SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(r.reference), false)
                .kind == cc::AstSymbolFunction)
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

VPRIV vir::SimplifyHost virbuild_simplify_host(CodegenContext *e)
{
    return vir::SimplifyHost{
        .host = e,
        .library_function = virbuild_host_library_function,
        .named_memcmp = virbuild_host_named_memcmp,
        .string_bytes = virbuild_host_string_bytes,
        .returns_twice = virbuild_host_returns_twice,
        .symbol_size = virbuild_host_symbol_size,
        .symbol_owns_storage = virbuild_host_symbol_owns_storage,
        .function_replaceable = virbuild_host_function_replaceable,
        .constant_integers = virbuild_host_constant_integers,
        .constant_data = virbuild_host_constant_data,
        .library_symbol = virbuild_host_library_symbol};
}
} // namespace codegen
