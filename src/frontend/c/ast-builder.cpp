/* ast-builder.cpp: the AST of a translation unit built by another front end
   (include/frontend/c/ast-builder.h), through C's own constructors */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "cc-internal.h"
#include "codegen/emit.h"
#include "frontend/c/ast-builder.h"
#include "common/span.h"
#include "common/hash.h"
#include "common/string-index.h"
#include "port/sync.h"

namespace cc
{

cc::Context *ast_builder_open(pp::Context *p, const cc::Options *o)
{
    cc::Context *c = cc::translation_unit_open(p, o);

    /* The builder is never inside a C scope, but what it builds is function
       bodies (a symbol it makes itself says its depth: ast_builder_symbol),
       and the builtins it calls (x86's pmovmskb128, ...) make their scratch
       variables with cc_symbol_new, at the scope's depth: at 0 such a variable
       is a file-scope one, a static in .bss that every thread shared.  A
       local one is at depth 1. */
    if (c)
        c->depth = 1, c->built = true;
    c->from_ast_builder = true;
    return c;
}

Ast *ast_builder_ast(cc::Context *c)
{
    return &c->ast;
}

/* the unit symbol table, built from the symbols the front end made: the
   back end reads them there (SymbolInfo::of) and not in c->syms */
static void unit_symbols_build(cc::Context *c)
{
    auto *table = static_cast<cc::UnitSymbol *>(heap_allocate(
        c, static_cast<size_t>(c->nsym) * sizeof(cc::UnitSymbol)));
    for (uint32_t s = 0; s < c->nsym; s++) {
        const cc::Sym &y = c->syms[s];
        uint32_t canonical = s;
        while (c->syms[canonical].next && c->syms[canonical].depth > 0)
            canonical = c->syms[canonical].next;
        table[s] = {.name = y.name,
                    .loc = y.loc,
                    .flags = y.flags,
                    .body = y.body,
                    .tdef = y.tdef,
                    .attrs = y.attrs,
                    .align = y.align,
                    .definition = y.definition,
                    .canonical = canonical,
                    .val = y.val,
                    .ty = y.ty,
                    .raw = y.raw,
                    .kind = y.kind,
                    .sc = y.sc,
                    .local = y.depth > 0};
    }
    c->usyms = table;
    c->nusym = c->nsym;
}

int ast_builder_emit(cc::Context *c)
{
    if (setjmp(c->bail))
        return c->errors + 1;
    if (c->o->emit && !c->errors)
        unit_symbols_build(c);
    if (c->o->emit && !c->errors)
        c->errors += codegen_unit_emit(c, c->o);
    return c->errors;
}

bool ast_builder_psabi_wanted(cc::Context *c, cc::AstQualifiedType t)
{
    return (c->o->target == pp::PpLinuxX8664) && cc::type_is_vector(c, t) &&
           cc::type_size(c, t) > 16;
}

void ast_builder_psabi_site(cc::Context *c, int kind, uint32_t key,
                            uint32_t location)
{
    cc::psabi_site_note(c, kind, key, location);
}

void ast_builder_psabi_call(cc::Context *c, uint32_t caller, uint32_t callee,
                            uint32_t location, cc::AstQualifiedType t,
                            bool result)
{
    /* (a function built again, for its flags, notes its calls again) */
    for (const cc::PsabiSite *site = c->psabi_sites; site; site = site->next)
        if (site->kind == cc::AstBuilderPsabiDirectCall &&
            site->key == caller && site->loc == location && site->type == t &&
            site->result == static_cast<uint32_t>(result))
            return;
    cc::psabi_site_note(c, cc::AstBuilderPsabiDirectCall, caller, location);
    c->psabi_sites->callee = callee;
    c->psabi_sites->type = t;
    c->psabi_sites->result = result;
}

void ast_builder_psabi_reporter(cc::Context *c,
                                bool (*report)(void *context, uint32_t location,
                                               const char *text),
                                void *context)
{
    c->psabi_report = report;
    c->psabi_context = context;
}

void ast_builder_close(cc::Context *c)
{
    cc::translation_unit_close(c);
}

static uint32_t ast_builder_identifier(cc::Context *c, const char *name,
                                       size_t length);

/* ---- types ---- */

cc::AstQualifiedType ast_builder_type_basic(int kind)
{
    return cc::type_basic(kind);
}

cc::AstQualifiedType ast_builder_type_qualified(cc::Context *c,
                                                cc::AstQualifiedType t,
                                                int qualifiers)
{
    return cc::type_qualify(c, t, qualifiers);
}

cc::AstQualifiedType ast_builder_type_pointer(cc::Context *c,
                                              cc::AstQualifiedType to)
{
    return cc::type_pointer(c, to);
}

cc::AstQualifiedType ast_builder_type_atomic(cc::Context *c,
                                             cc::AstQualifiedType value)
{
    return cc::type_atomic(c, value, 0);
}

cc::AstQualifiedType ast_builder_type_complex(cc::Context *c,
                                              cc::AstQualifiedType element)
{
    return cc::type_complex(c, element);
}

cc::AstQualifiedType ast_builder_type_ext_vector(cc::Context *c,
                                                 cc::AstQualifiedType element,
                                                 uint64_t count)
{
    /* clang: a vector of bool holds a bit per element (as declaration.cpp) */
    bool bits = AST_TYPE_KIND(c, element) == cc::AstTypeBool;
    uint64_t bytes = count * cc::type_size(c, element);
    if (bits)
        bytes = (count + 7) / 8;
    uint64_t size = 1;
    while (size < bytes)
        size <<= 1;
    cc::Ctype v = *AST_TYPE(c, cc::type_vector(c, element, (uint32_t)size));
    v.ext = static_cast<uint16_t>(count);
    if (bits) {
        v.n = static_cast<uint32_t>(count);
        if (CC_X86_64(c))
            v.align = static_cast<uint32_t>(size);
    }
    return AST_QUALIFIED_TYPE(cc::type_intern(c, &v), 0);
}

cc::AstQualifiedType ast_builder_type_vector(cc::Context *c,
                                             cc::AstQualifiedType element,
                                             uint64_t count)
{
    return cc::type_vector(
        c, element, static_cast<uint32_t>(count * cc::type_size(c, element)));
}

cc::AstQualifiedType ast_builder_type_array(cc::Context *c,
                                            cc::AstQualifiedType element,
                                            uint64_t count, bool known)
{
    if (!known)
        return cc::type_array(c, element, 0, cc::AstTypeFlagIncomplete);
    return cc::type_array(c, element, count, 0);
}

cc::AstQualifiedType ast_builder_type_vla(cc::Context *c,
                                          cc::AstQualifiedType element,
                                          uint32_t size)
{
    return cc::type_vla(c, element, size);
}

uint32_t ast_builder_vla_bounds_evaluated(cc::Context *c,
                                          cc::AstQualifiedType t,
                                          uint32_t value)
{
    return cc::vla_bounds_capture(c, t, 0, value, AST_NODE(value)->loc);
}

uint32_t ast_builder_sizeof_vla(cc::Context *c, cc::AstQualifiedType t)
{
    uint32_t n = cc::node_new(c, cc::AstNodeSizeofVla, c->t_size, 0);

    AST_NODE(n)->b = t;
    return n;
}

cc::AstQualifiedType
ast_builder_type_function(cc::Context *c, cc::AstQualifiedType result,
                          const cc::AstQualifiedType *parameters,
                          uint32_t count, bool variadic)
{
    int flags = 0;

    if (variadic)
        flags = cc::AstTypeFlagVariadic;
    return cc::type_function(c, result, parameters, count, flags);
}

cc::AstQualifiedType ast_builder_type_ptrdiff(cc::Context *c)
{
    return c->t_ptrdiff;
}

cc::AstQualifiedType ast_builder_type_va_list(cc::Context *c)
{
    return c->t_valist;
}

cc::AstQualifiedType ast_builder_type_va_list_tag(cc::Context *c)
{
    return AST_QUALIFIED_TYPE(c->types.tags[c->valist_tag].ty, 0);
}

uint64_t ast_builder_type_size(cc::Context *c, cc::AstQualifiedType t)
{
    return cc::type_size(c, t);
}

cc::AstQualifiedType ast_builder_type_record(cc::Context *c, const char *name,
                                             size_t length, bool is_union)
{
    uint32_t ti =
        cc::tag_new(c, is_union ? cc::AstTypeUnion : cc::AstTypeStruct,
                    ast_builder_identifier(c, name, length), 0);

    return AST_QUALIFIED_TYPE(c->types.tags[ti].ty, 0);
}

void ast_builder_type_record_complete(
    cc::Context *c, cc::AstQualifiedType record,
    const cc::AstQualifiedType *fields, const char *const *names,
    const size_t *lengths, const uint32_t *aligned, const uint8_t *packed,
    const int32_t *widths, uint32_t count)
{
    cc::Tag *r = &c->types.tags[AST_TYPE(c, record)->aux];

    r->nfield = count;
    r->f = static_cast<cc::Field *>(
        cc::heap_allocate(c, (count ? count : 1) * sizeof(cc::Field)));
    memset(r->f, 0, (count ? count : 1) * sizeof(cc::Field));
    for (uint32_t i = 0; i < count; i++) {
        r->f[i].ty = fields[i];
        r->f[i].name = ast_builder_identifier(c, names[i], lengths[i]);
        if (widths && widths[i] >= 0) {
            r->f[i].bitfield = 1;
            r->f[i].width = static_cast<uint16_t>(widths[i]);
        }
    }
    r->flags |= cc::AstRecordFlagComplete;
    cc::layout_record(c, r, aligned, packed);
}

void ast_builder_type_record_aligned(cc::Context *c,
                                     cc::AstQualifiedType record,
                                     uint32_t alignment)
{
    c->types.tags[AST_TYPE(c, record)->aux].maxalign = alignment;
}

void ast_builder_type_record_in_memory(cc::Context *c,
                                       cc::AstQualifiedType record)
{
    c->types.tags[AST_TYPE(c, record)->aux].flags |=
        cc::AstRecordFlagCallsInMemory;
}

void ast_builder_type_record_no_data(cc::Context *c,
                                     cc::AstQualifiedType record)
{
    c->types.tags[AST_TYPE(c, record)->aux].flags |= cc::AstRecordFlagNoData;
}

uint64_t ast_builder_type_record_offset(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field)
{
    return c->types.tags[AST_TYPE(c, record)->aux].f[field].off / 8;
}

uint64_t ast_builder_type_record_bit_offset(cc::Context *c,
                                            cc::AstQualifiedType record,
                                            uint32_t field)
{
    return c->types.tags[AST_TYPE(c, record)->aux].f[field].off;
}

void ast_builder_type_record_set_offset(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field, uint64_t bit_offset)
{
    c->types.tags[AST_TYPE(c, record)->aux].f[field].off = bit_offset;
}

void ast_builder_type_record_set_size(cc::Context *c,
                                      cc::AstQualifiedType record,
                                      uint64_t size, uint32_t align)
{
    c->types.tags[AST_TYPE(c, record)->aux].size = size;
    c->types.tags[AST_TYPE(c, record)->aux].align = align;
    AST_TYPE(c, record)->size = size;
    AST_TYPE(c, record)->align = align;
}

/* ---- symbols ---- */

/* an interned identifier of a name that need not outlive the call */
static uint32_t ast_builder_identifier(cc::Context *c, const char *name,
                                       size_t length)
{
    char *padded = nullptr;

    if (!length)
        return 0;
    padded = static_cast<char *>(cc::heap_allocate(c, length + 17));
    memcpy(padded, name, length);
    memset(padded + length, 0, 17);
    return common::intern_copy(padded, length);
}

uint32_t ast_builder_symbol(cc::Context *c, int kind, const char *name,
                            size_t length, cc::AstQualifiedType t, int storage,
                            uint32_t flags, uint32_t depth)
{
    uint32_t s =
        cc::symbol_new(c, kind, ast_builder_identifier(c, name, length), t, 0);

    c->syms[s].sc = static_cast<uint8_t>(storage);
    c->syms[s].flags = flags;
    c->syms[s].depth = depth;
    return s;
}

/* the symbol's attribute record, made at its first use */
static Attrs *ast_builder_attributes(cc::Context *c, uint32_t s)
{
    if (!c->syms[s].attrs) {
        c->syms[s].attrs = c->nattr++;
        memset(&c->attr[c->syms[s].attrs], 0, sizeof(Attrs));
    }
    return &c->attr[c->syms[s].attrs];
}

void ast_builder_symbol_constructor(cc::Context *c, uint32_t s)
{
    ast_builder_attributes(c, s)->constructor = 1;
}

void ast_builder_symbol_destructor(cc::Context *c, uint32_t s)
{
    ast_builder_attributes(c, s)->destructor = 1;
}

void ast_builder_symbol_priority(cc::Context *c, uint32_t s, uint32_t priority)
{
    ast_builder_attributes(c, s)->prio = static_cast<uint16_t>(priority);
}

void ast_builder_symbol_cleanup(cc::Context *c, uint32_t s, uint32_t function)
{
    ast_builder_attributes(c, s)->cleanup = function;
    cc::ast_builder_exceptions_ready(c,
                                     true); /* (the builder's users are C++) */
    c->syms[function].flags |=
        cc::AstSymbolFlagReferenced | cc::AstSymbolFlagUsed;
}

void ast_builder_symbol_keep(cc::Context *c, uint32_t s)
{
    ast_builder_attributes(c, s)->used = 1;
    /* (codegen's roots are the top-level symbols, a block's static too) */
    if (c->syms[s].depth)
        cc::ast_builder_toplevel(c, s);
}

void ast_builder_symbol_with_function(cc::Context *c, uint32_t s)
{
    ast_builder_attributes(c, s)->used = 1;
}

/* a string of the symbol's attributes: its index + 1 */
static uint32_t ast_builder_attribute_string(cc::Context *c, const char *name,
                                             size_t length)
{
    char *keep = static_cast<char *>(cc::heap_allocate(c, length + 1));
    uint32_t i = c->nstr++;

    memcpy(keep, name, length);
    keep[length] = 0;
    c->strs[i] = VCC_LITERAL(Cstr, keep, (uint32_t)length + 1, 1,
                             (uint8_t)lex::LexTokenString);
    return i + 1;
}

void ast_builder_symbol_assembler_name(cc::Context *c, uint32_t s,
                                       const char *name, size_t length)
{
    ast_builder_attributes(c, s)->asmname =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_debug_name(cc::Context *c, uint32_t s, const char *name,
                                   size_t length)
{
    if (c->describe_location) /* (-g) */
        ast_builder_attributes(c, s)->debug_name =
            ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_debug_kind(cc::Context *c, uint32_t s, int kind)
{
    if (c->describe_location) /* (-g) */
        ast_builder_attributes(c, s)->debug_kind = static_cast<uint8_t>(kind);
}

void ast_builder_type_record_debug_kind(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field, int kind,
                                        cc::AstQualifiedType base)
{
    c->types.tags[AST_TYPE(c, record)->aux].f[field].debug_kind =
        static_cast<uint8_t>(kind);
    c->types.tags[AST_TYPE(c, record)->aux].f[field].debug_base = base;
}

void ast_builder_symbol_debug_scope(cc::Context *c, uint32_t s,
                                    const char *scope, size_t length)
{
    if (c->describe_location && length) /* (-g) */
        ast_builder_attributes(c, s)->debug_scope =
            ast_builder_attribute_string(c, scope, length);
}

void ast_builder_type_record_debug_name(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        const char *name, size_t length,
                                        const char *scope, size_t scope_length)
{
    cc::Tag *r = nullptr;

    if (!c->describe_location) /* (-g) */
        return;
    r = &c->types.tags[AST_TYPE(c, record)->aux];
    if (length)
        r->debug_name = ast_builder_attribute_string(c, name, length);
    if (scope_length)
        r->debug_scope = ast_builder_attribute_string(c, scope, scope_length);
}

void ast_builder_symbol_debug_type(cc::Context *c, uint32_t s,
                                   cc::AstQualifiedType t)
{
    if (c->describe_location && t) /* (-g) */
        ast_builder_attributes(c, s)->debug_type = t;
}

void ast_builder_type_record_debug_type(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field, cc::AstQualifiedType t)
{
    c->types.tags[AST_TYPE(c, record)->aux].f[field].debug_type = t;
}

cc::AstQualifiedType ast_builder_type_debug_enum(
    cc::Context *c, const char *name, size_t length, const char *scope,
    size_t scope_length, cc::AstQualifiedType underlying,
    const uint32_t *enumerators, uint32_t count, bool scoped)
{
    uint32_t ti = cc::tag_new(c, cc::AstTypeEnum, 0, 0);
    cc::Tag *r = &c->types.tags[ti];
    cc::AstQualifiedType t = AST_QUALIFIED_TYPE(r->ty, 0);

    AST_TYPE(c, t)->base = underlying;
    AST_TYPE(c, t)->size = AST_TYPE(c, underlying)->size;
    AST_TYPE(c, t)->align = AST_TYPE(c, underlying)->align;
    r->enums = cc::ast_builder_list(c, enumerators, count);
    r->nenum = count;
    if (scoped)
        r->flags |= cc::AstRecordFlagEnumScoped;
    cc::ast_builder_type_record_debug_name(c, t, name, length, scope,
                                           scope_length);
    return t;
}

uint32_t ast_builder_debug_enumerator(cc::Context *c, const char *name,
                                      size_t length, int64_t value)
{
    uint32_t s = cc::symbol_new(c, cc::AstSymbolEnumerator,
                                ast_builder_identifier(c, name, length), 0, 0);

    c->syms[s].val = value;
    return s;
}

void ast_builder_symbol_debug_class(cc::Context *c, uint32_t s,
                                    cc::AstQualifiedType record)
{
    if (c->describe_location) /* (-g) */
        ast_builder_attributes(c, s)->debug_class = record;
}

void ast_builder_type_record_debug_virtual_bases(cc::Context *c,
                                                 cc::AstQualifiedType record,
                                                 const uint32_t *pairs,
                                                 uint32_t count)
{
    cc::Tag *r = &c->types.tags[AST_TYPE(c, record)->aux];

    r->debug_virtual_bases = cc::ast_builder_list(c, pairs, 2 * count);
    r->debug_virtual_base_count = count;
}

void ast_builder_symbol_debug_owner(cc::Context *c, uint32_t s,
                                    uint32_t function)
{
    if (c->describe_location && function) /* (-g) */
        ast_builder_attributes(c, s)->debug_owner = function;
}

void ast_builder_symbol_alias(cc::Context *c, uint32_t s, const char *name,
                              size_t length)
{
    ast_builder_attributes(c, s)->alias =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_comdat(cc::Context *c, uint32_t s, const char *name,
                               size_t length)
{
    ast_builder_attributes(c, s)->comdat =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_section(cc::Context *c, uint32_t s, const char *name,
                                size_t length)
{
    ast_builder_attributes(c, s)->section =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_visibility(cc::Context *c, uint32_t s, const char *name,
                                   size_t length)
{
    ast_builder_attributes(c, s)->visibility =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_target(cc::Context *c, uint32_t s, const char *features,
                               size_t length)
{
    /* (clang takes white space around a feature, as its headers write) */
    uint32_t string = ast_builder_attribute_string(c, features, length);
    char *packed = const_cast<char *>(c->strs[string - 1].s), *to = packed;
    for (const char *from = packed; *from; from++)
        if (*from != ' ')
            *to++ = *from;
    *to = 0;
    cc::x86_target_attribute_parse(c, ast_builder_attributes(c, s), string, 0);
}

void ast_builder_symbol_align(cc::Context *c, uint32_t s, uint32_t alignment)
{
    common::keep_max(c->syms[s].align, alignment);
}

static uint32_t ast_builder_runtime_function(cc::Context *c, const char *name,
                                             bool pointer_parameter)
{
    cc::AstQualifiedType p = cc::ast_builder_type_pointer(
        c, cc::ast_builder_type_basic(cc::AstTypeVoid));
    uint32_t count = 0;

    if (pointer_parameter)
        count = 1;
    cc::AstQualifiedType t = cc::ast_builder_type_function(
        c, cc::ast_builder_type_basic(cc::AstTypeVoid), &p, count, false);
    uint32_t s = cc::ast_builder_symbol(
        c, cc::AstSymbolFunction, name, strlen(name), t, cc::AstStorageExtern,
        cc::AstSymbolFlagReferenced | cc::AstSymbolFlagUsed, 0);

    return s;
}

codegen::gen::PrebuiltFunctions *
ast_builder_prebuilt_functions(cc::Context *c, vir::Target target)
{
    if (!c->prebuilt_functions)
        c->prebuilt_functions = codegen::gen::PrebuiltFunctions::create(target);
    return c->prebuilt_functions;
}

const cc::Options *ast_builder_options(const cc::Context *c)
{
    return c->o;
}

void ast_builder_exception_symbols(const cc::Context *c, uint32_t *personality,
                                   uint32_t *begin_catch, uint32_t *terminate)
{
    *personality = c->eh_personality_sym;
    *begin_catch = c->eh_begin_catch_sym;
    *terminate = c->eh_terminate_sym;
}

void ast_builder_exceptions_ready(cc::Context *c, bool cxx)
{
    if (!c->o->eh && !c->o->ms_eh)
        return;
    if (c->eh_resume_sym && !(cxx && !c->eh_begin_catch_sym))
        return;
    if (!c->eh_resume_sym)
        c->eh_resume_sym =
            ast_builder_runtime_function(c, "_Unwind_Resume", true);
    /* (a TU that began with C's cleanups and gets a try block: C++'s personality from here on, the one
       the unit's tail names; C's cannot match a catch type) */
    if (c->o->ms_eh) {
        /* [ext:microsoft] the handler named by .seh_handler, and the resume
           that continues an unwind (libvccrt); no catch yet (EW3) */
        c->eh_begin_catch_sym =
            ast_builder_runtime_function(c, "__cxa_begin_catch", true);
        c->eh_terminate_sym = ast_builder_runtime_function(c, "abort", false);
        c->eh_personality = "__vccxx_handler";
        c->eh_personality_sym =
            ast_builder_runtime_function(c, c->eh_personality, false);
    } else if (cxx) {
        c->eh_begin_catch_sym =
            ast_builder_runtime_function(c, "__cxa_begin_catch", true);
        c->eh_terminate_sym =
            ast_builder_runtime_function(c, "_ZSt9terminatev", false);
        c->eh_personality = "__gxx_personality_v0";
        c->eh_personality_sym =
            ast_builder_runtime_function(c, c->eh_personality, false);
    } else {
        c->eh_terminate_sym = ast_builder_runtime_function(c, "abort", false);
        c->eh_personality = "__gcc_personality_v0";
        c->eh_personality_sym =
            ast_builder_runtime_function(c, c->eh_personality, false);
    }
}

void ast_builder_symbol_flags_add(cc::Context *c, uint32_t s, uint32_t flags)
{
    c->syms[s].flags |= flags;
}

void ast_builder_symbol_preserve(cc::Context *c, uint32_t s,
                                 AstPreserve preserve)
{
    Attrs a = {};

    a.preserve = preserve;
    cc::attribute_apply_symbol(c, &c->syms[s], &a);
}

void ast_builder_symbol_raw_data(cc::Context *c, uint32_t s,
                                 const uint8_t *bytes, uint32_t size,
                                 const cc::RawRelocation *relocations,
                                 uint32_t relocation_count)
{
    auto *kept =
        static_cast<cc::RawData *>(cc::heap_allocate(c, sizeof(cc::RawData)));
    auto *data = static_cast<uint8_t *>(cc::heap_allocate(c, size));
    auto *moves = static_cast<cc::RawRelocation *>(
        cc::heap_allocate(c, sizeof(cc::RawRelocation) * relocation_count));
    /* (an empty array's data has no bytes: a null pointer to memcpy is
       undefined) */
    if (size)
        memcpy(data, bytes, size);
    if (relocation_count)
        memcpy(moves, relocations,
               sizeof(cc::RawRelocation) * relocation_count);
    *kept = {.bytes = data,
             .size = size,
             .relocations = moves,
             .relocation_count = relocation_count};
    c->syms[s].raw = kept;
}

void ast_builder_symbol_body(cc::Context *c, uint32_t s, uint32_t node)
{
    c->syms[s].body = node;
}

void ast_builder_symbol_define(cc::Context *c, uint32_t s,
                               const uint32_t *parameters, uint32_t count,
                               uint32_t location)
{
    c->syms[s].definition = {.parameters =
                                 ast_builder_list(c, parameters, count),
                             .parameter_count = count,
                             .location = 0,
                             .defined = true};
    if (c->describe_location)
        c->syms[s].definition.location = location;
    c->syms[s].flags |= cc::AstSymbolFlagDefined;
}

void ast_builder_symbol_define_as(cc::Context *c, uint32_t s, uint32_t like)
{
    c->syms[s].definition = c->syms[like].definition;
    c->syms[s].flags |= cc::AstSymbolFlagDefined;
}

void ast_builder_toplevel(cc::Context *c, uint32_t s)
{
    c->toplevel[c->ntoplevel++] = s;
}

/* ---- nodes ---- */

bool ast_builder_node_is_call(cc::Context *c, uint32_t n)
{
    return c->nodes[n].op == cc::AstNodeCall;
}

void ast_builder_location_describer(
    cc::Context *c,
    bool (*describe)(void *context, uint32_t location, const char **name,
                     uint32_t *line, uint32_t *column),
    void *context)
{
    c->describe_location = describe;
    c->describe_location_context = context;
}

void ast_builder_node_location(cc::Context *c, uint32_t n, uint32_t location)
{
    if (c->describe_location)
        c->nodes[n].loc = location;
}

bool ast_builder_debugging(cc::Context *c)
{
    return c->describe_location != nullptr;
}

uint32_t ast_builder_location(cc::Context *c, uint32_t location)
{
    uint32_t previous = c->builder_location;

    if (c->describe_location)
        c->builder_location = location;
    return previous;
}

uint32_t ast_builder_node(cc::Context *c, int op, cc::AstQualifiedType t,
                          uint32_t a, uint32_t b, uint32_t c_, uint16_t aux,
                          uint8_t flags)
{
    uint32_t n = cc::node_new(c, op, t, c->builder_location);

    c->nodes[n].a = a;
    c->nodes[n].b = b;
    c->nodes[n].c = c_;
    c->nodes[n].aux = aux;
    c->nodes[n].flags = flags;
    return n;
}

uint32_t ast_builder_member(cc::Context *c, uint32_t object, uint32_t field,
                            cc::AstQualifiedType t)
{
    uint32_t n = cc::node_new(c, cc::AstNodeMember, t, 0);
    cc::AstQualifiedType record =
        AST_QUALIFIED_TYPE_UNQUALIFIED(c->nodes[object].ty);

    c->nodes[n].a = object;
    c->nodes[n].b = AST_TYPE(c, record)->aux;
    c->nodes[n].c = field;
    c->nodes[n].flags = c->nodes[object].flags & cc::AstNodeFlagLvalue;
    return n;
}

uint32_t ast_builder_list(cc::Context *c, const uint32_t *items, uint32_t count)
{
    cc::IdList l;

    cc::id_list_init(&l);
    for (auto item : common::vspan(items, count))
        cc::id_list_append(c, &l, item);
    return cc::id_list_freeze(c, &l);
}

/* a builtin the table's own node is (a library builtin is a call of the
   library function: not one) */
/* the builtin table's rows by name, the first of each name that is not a
   library builtin: the C++ parser asks for every name it classifies, and a
   scan of the table (strlen of each row) was 3% of a V8 TU */
static common::StringIndex ast_builder_builtin_names;
static port::Once ast_builder_builtin_names_once = PORT_ONCE_INIT;

static const char *ast_builder_builtin_name(const void *entries, uint32_t index,
                                            uint32_t *length)
{
    const char *name = (static_cast<const cc::Builtin *>(entries))[index].name;
    *length = static_cast<uint32_t>(strlen(name));
    return name;
}

static void ast_builder_builtin_names_init()
{
    const cc::Builtin *table = cc::builtin_table_get();
    for (uint32_t i = 0; table[i].name; i++)
        if (table[i].id != cc::CcBuiltinLibrary &&
            common::string_index_find(
                &ast_builder_builtin_names, table, ast_builder_builtin_name,
                table[i].name, static_cast<uint32_t>(strlen(table[i].name))) ==
                VSTRING_INDEX_NONE)
            common::string_index_add(&ast_builder_builtin_names, table,
                                     ast_builder_builtin_name, i);
}

static const cc::Builtin *ast_builder_builtin(const char *name, size_t length)
{
    const cc::Builtin *table = cc::builtin_table_get();
    uint32_t i = 0;

    if (length >= UINT32_MAX)
        return nullptr;
    port::once(&ast_builder_builtin_names_once, ast_builder_builtin_names_init);
    i = common::string_index_find(&ast_builder_builtin_names, table,
                                  ast_builder_builtin_name, name,
                                  static_cast<uint32_t>(length));
    if (i == VSTRING_INDEX_NONE)
        return nullptr;
    return &table[i];
}

const char *ast_builder_builtin_signature(const char *name, size_t length)
{
    const cc::Builtin *b = ast_builder_builtin(name, length);
    if (b) {
        return b->sig;
    }
    return nullptr;
}

bool ast_builder_library_builtin(const char *name, size_t length,
                                 const char **signature, bool *clang_encoding,
                                 const char **symbol)
{
    std::array<char, 128> full;
    int enc = 0;

    if (length + 11 > sizeof full)
        return false;
    memcpy(full.data(), name, length);
    full[length] = 0;
    *signature = cc::builtin_library_signature(full.data(), &enc);
    if (!*signature)
        return false;
    *clang_encoding = enc != 0;
    memcpy(full.data(), "__builtin_", 10);
    memcpy(full.data() + 10, name, length);
    *symbol = cc::library_builtin_symbol(full.data(), length + 10);
    return true;
}

bool ast_builder_symbol_has_x86_feature(const cc::Context *c, uint32_t symbol,
                                        const char *name)
{
    int bit = x86_feature_find(name);
    return bit >= 0 && x86_feature_has(cc::x86_features_get(c, symbol),
                                       static_cast<unsigned>(bit));
}

bool ast_builder_atomic_shape(const char *name, size_t length, int *written,
                              int *result)
{
    const cc::Builtin *b = ast_builder_builtin(name, length);
    if (!b || !cc::builtin_is_atomic(b))
        return false;
    cc::builtin_atomic_shape(b, written, result);
    return true;
}

uint32_t ast_builder_builtin_call(cc::Context *c, const char *name,
                                  size_t length, cc::AstQualifiedType t,
                                  const uint32_t *args, uint32_t count)
{
    const cc::Builtin *b = ast_builder_builtin(name, length);
    if (!b)
        return 0;
    /* a builtin with a C body: the body's tree */
    if (b->body) {
        const struct cc::BodyBinding *k = cc::builtin_body_find(c, b);

        if (k)
            return cc::builtin_body_apply(c, k, b, args, count, 0);
    }
    /* an __atomic_*, __sync_* or __c11_atomic_* call: the conversions of
       the parsed call, then its node (the C++ front end has checked the
       arguments) */
    if (cc::builtin_is_atomic(b)) {
        cc::IdList atomic;
        cc::id_list_init(&atomic);
        for (auto arg : common::vspan(args, count))
            cc::id_list_append(c, &atomic, arg);
        return cc::builtin_atomic_apply(c, b, &atomic, 0);
    }
    /* the lock-free queries: constants where the size decides, else the
       runtime call */
    if (b->id == cc::CcBuiltinAtomicLockFree) {
        cc::IdList query;
        cc::id_list_init(&query);
        for (auto arg : common::vspan(args, count))
            cc::id_list_append(c, &query, arg);
        return cc::builtin_atomic_lock_free_apply(c, b, &query, 0);
    }
    /* the typed overflow builtins (__builtin_sadd_overflow, ...): the
       operands converted to the parameters' types, as the parsed call does
       (the C++ front end has checked the arguments' types) */
    if ((b->id == cc::CcBuiltinAddOverflow ||
         b->id == cc::CcBuiltinSubOverflow ||
         b->id == cc::CcBuiltinMulOverflow) &&
        b->sig[1] != '.' && count == 3) {
        const cc::Ctype *f = AST_TYPE(c, cc::builtin_type(c, b));
        cc::IdList typed;
        cc::id_list_init(&typed);
        for (uint32_t i = 0; i < count; i++) {
            uint32_t a = args[i];
            if (i < 2)
                a = cc::conversion_apply(c, a, c->types.params[f->aux + i]);
            cc::id_list_append(c, &typed, a);
        }
        return cc::builtin_node_new(c, b->id, t, 0, &typed);
    }
    /* the parser's tree of conditionals, as for C */
    if (b->id == cc::CcBuiltinFpclassify && count == 6)
        return cc::fpclassify_build(c, args, 0);
    /* the generic bit counts: the operand's precision, lowered from the
       nodes as for C (the C++ front end has checked the arguments) */
    if ((b->id == cc::CcBuiltinClzg || b->id == cc::CcBuiltinCtzg ||
         b->id == cc::CcBuiltinPopcountg) &&
        count >= 1 && count <= 2) {
        uint32_t fallback = 0;
        if (count == 2)
            fallback = cc::conversion_apply(c, args[1],
                                            cc::type_basic(cc::AstTypeInt));
        return cc::builtin_bit_count_lower(
            c, b->id, cc::conversion_decay(c, args[0]), fallback, 0);
    }
    if (b->id == cc::CcBuiltinCpuSupports || b->id == cc::CcBuiltinCpuIs ||
        b->id == cc::CcBuiltinCpuInit) {
        cc::IdList queried;
        cc::id_list_init(&queried);
        for (auto arg : common::vspan(args, count))
            cc::id_list_append(c, &queried, cc::conversion_decay(c, arg));
        return cc::builtin_x86_cpu_build(c, b, &queried, 0);
    }
    /* the x86 vector builtins expanded into lanes, as the parsed call does:
       the arguments converted to the signature's types first */
    if (b->id == cc::CcBuiltinX86Simd || b->id == cc::CcBuiltinX86Instruction ||
        b->id == cc::CcBuiltinX86Stencil || b->id == cc::CcBuiltinX86Pcmpstr) {
        const cc::Ctype *f = AST_TYPE(c, cc::builtin_type(c, b));
        cc::IdList typed;
        cc::id_list_init(&typed);
        for (uint32_t i = 0; i < count; i++) {
            uint32_t a = args[i];
            if (i < f->n)
                a = cc::conversion_apply(c, a, c->types.params[f->aux + i]);
            cc::id_list_append(c, &typed, a);
        }
        if (b->id == cc::CcBuiltinX86Instruction)
            return cc::builtin_x86_instruction_build(c, b, &typed, t, 0);
        if (b->id == cc::CcBuiltinX86Stencil)
            return cc::builtin_x86_stencil_build(c, b, &typed, t, 0);
        if (b->id == cc::CcBuiltinX86Pcmpstr)
            return cc::builtin_x86_pcmpstr_build(c, b, &typed, t, 0);
        return cc::builtin_x86_simd_build(c, b, &typed, t, 0);
    }
    if (b->id == cc::CcBuiltinIsfpclass && count == 2)
        return cc::builtin_isfpclass_build(c, b, args, 0);
    cc::IdList list;
    cc::id_list_init(&list);
    for (auto arg : common::vspan(args, count))
        cc::id_list_append(c, &list, arg);
    /* (nan of a string folding does not know: the library's, as C's) */
    if ((b->id == cc::CcBuiltinNan || b->id == cc::CcBuiltinNanf ||
         b->id == cc::CcBuiltinNans) &&
        count == 1) {
        uint32_t n = cc::builtin_node_new(c, b->id, t, 0, &list);
        cc::Value cv;
        if (cc::eval(c, n, &cv) &&
            (cv.kind == cc::CcValueInteger || cv.kind == cc::CcValueFloat))
            return n;
        return cc::builtin_library_call_build(c, b, cc::builtin_type(c, b), t,
                                              &list, 0);
    }
    return cc::builtin_node_new(c, b->id, t, 0, &list);
}

int ast_builder_x86_header_params(const char *name, size_t length)
{
    return cc::x86_header_body_params(name, length);
}

uint32_t ast_builder_x86_header_call(cc::Context *c, const char *name,
                                     size_t length, const uint32_t *args,
                                     uint32_t n)
{
    return cc::x86_header_call_build(c, name, length, args, n, 0);
}

uint32_t ast_builder_abs_call(cc::Context *c, const char *name, size_t length,
                              uint32_t arg, bool builtin)
{
    if (!builtin && (c->o->no_builtin ||
                     cc::library_builtin_is_disabled(c->o, name, length)))
        return 0;
    return cc::builtin_abs_build(c, name, length, arg, 0);
}

uint32_t ast_builder_math_call(cc::Context *c, const char *name, size_t length,
                               uint32_t call, bool builtin)
{
    if (!builtin && (c->o->no_builtin ||
                     cc::library_builtin_is_disabled(c->o, name, length)))
        return 0;
    return cc::builtin_math_inline_build(c, name, length, call, 0);
}

CC_PRIVATE uint32_t library_call_build(cc::Context *c, const char *name,
                                       common::VspanRange<const uint32_t> args,
                                       uint32_t loc)
{
    const cc::Builtin *b = cc::builtin_table_get();

    /* (ast_builder_builtin leaves the library ones out) */
    while (b->name && strcmp(b->name, name))
        b++;
    if (!b->name)
        return 0;
    cc::AstQualifiedType ft = cc::builtin_type(c, b);
    const cc::Ctype *f = AST_TYPE(c, ft);
    cc::IdList typed;

    cc::id_list_init(&typed);
    for (uint32_t i = 0; i < args.size(); i++)
        cc::id_list_append(
            c, &typed,
            cc::conversion_apply(c, args[i], c->types.params[f->aux + i]));
    uint32_t s = cc::symbol_new(c, cc::AstSymbolBuiltin, 0, ft, loc);

    c->syms[s].val = b - cc::builtin_table_get();
    uint32_t fn = cc::node_new(c, cc::AstNodeVariable, ft, loc);

    AST_NODE(fn)->a = s;
    cc::AstQualifiedType result =
        AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, ft)->base);
    uint32_t call = cc::node_new(c, cc::AstNodeCall, result, loc);

    AST_NODE(call)->a = cc::conversion_decay(c, fn);
    AST_NODE(call)->b = cc::id_list_freeze(c, &typed);
    AST_NODE(call)->c = typed.n;
    return call;
}

uint32_t ast_builder_library_forward(cc::Context *c, const char *name,
                                     size_t length, cc::AstQualifiedType result,
                                     const uint32_t *args, uint32_t n)
{
    if (c->o->no_builtin || cc::library_builtin_is_disabled(c->o, name, length))
        return 0;
    return cc::library_forward_build(c, name, length, result, args, n, 0);
}

uint32_t ast_builder_shuffle_vector(cc::Context *c, cc::AstQualifiedType t,
                                    uint32_t a, uint32_t b,
                                    const int32_t *indices, uint32_t count)
{
    std::array<uint32_t, 2 + 64> items;
    uint32_t n = 0;
    items[n++] = a;
    items[n++] = b;
    for (uint32_t i = 0; i < count && n < 2 + 64; i++)
        items[n++] = cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AstTypeInt), indices[i]);
    return cc::ast_builder_node(c, cc::AstNodeBuiltin, t, 0,
                                cc::ast_builder_list(c, items.data(), n), n,
                                cc::CcBuiltinShufflevector, 0);
}

uint32_t ast_builder_vector_saturate(cc::Context *c, bool sub, uint32_t a,
                                     uint32_t b)
{
    return cc::vector_saturate(c, sub, a, b, 0);
}

uint32_t ast_builder_vector_minmax(cc::Context *c, bool max, uint32_t a,
                                   uint32_t b)
{
    return cc::vector_minmax(c, max, a, b, 0);
}

uint32_t ast_builder_vector_abs(cc::Context *c, uint32_t a)
{
    return cc::vector_abs(c, a, 0);
}

uint32_t ast_builder_vector_reduce(cc::Context *c, int op, uint32_t a)
{
    return cc::vector_reduce(c, op, a, 0);
}

uint32_t ast_builder_x86_generic(cc::Context *c, const char *name,
                                 const uint32_t *values, uint32_t n)
{
    return cc::x86_generic_build(c, name, values, n, 0);
}

/* the node an operand stands for: a constant itself, a value by a local of
   its type (nothing reads the value, only its type and which are constants) */
static uint32_t ast_builder_operand_node(cc::Context *c,
                                         const AstBuilderOperand &operand)
{
    if (operand.constant)
        return ast_builder_integer(c, operand.type, operand.value);
    uint32_t s = ast_builder_symbol(c, cc::AstSymbolVariable, "", 0,
                                    operand.type, cc::AstStorageAuto, 0, 1);
    return ast_builder_node(c, cc::AstNodeVariable, operand.type, s, 0, 0, 0,
                            cc::AstNodeFlagLvalue);
}

uint32_t ast_builder_x86_operands_call(cc::Context *c, const char *name,
                                       size_t length, cc::AstQualifiedType t,
                                       const AstBuilderOperand *operands,
                                       uint32_t count)
{
    std::array<uint32_t, 32> nodes = {};
    if (count > nodes.size())
        return 0;
    for (uint32_t i = 0; i < count; i++)
        nodes[i] = ast_builder_operand_node(c, operands[i]);
    return ast_builder_builtin_call(c, name, length, t, nodes.data(), count);
}

uint32_t ast_builder_x86_generic_operands(cc::Context *c, const char *name,
                                          const AstBuilderOperand *operands,
                                          uint32_t count)
{
    std::array<uint32_t, 32> nodes = {};
    if (count > nodes.size())
        return 0;
    for (uint32_t i = 0; i < count; i++)
        nodes[i] = ast_builder_operand_node(c, operands[i]);
    return ast_builder_x86_generic(c, name, nodes.data(), count);
}

uint32_t ast_builder_complex(cc::Context *c, cc::AstQualifiedType t,
                             uint32_t re, uint32_t im)
{
    uint32_t p0 = 0, p1 = 0;
    re = cc::lowering_once(c, cc::node_rvalue(c, re), &p0);
    im = cc::lowering_once(c, cc::node_rvalue(c, im), &p1);
    return cc::lowering_sequence(
        c, p0,
        cc::lowering_sequence(c, p1, cc::complex_node_new(c, t, re, im, 0)));
}

uint32_t ast_builder_complex_part(cc::Context *c, uint32_t v, int op)
{
    if (op == 0 || op == 1)
        return cc::complex_part(c, v, op);
    uint32_t pre = 0;
    v = cc::lowering_once(c, cc::node_rvalue(c, v), &pre);
    cc::AstQualifiedType vt = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(v)->ty);
    cc::AstQualifiedType et = cc::complex_element_type(c, vt);
    uint32_t re = cc::node_rvalue(c, cc::complex_part(c, v, 0));
    uint32_t im = cc::node_rvalue(c, cc::complex_part(c, v, 1));
    uint32_t neg_im = cc::node_new(c, cc::AstNodeUnary, et, 0);
    AST_NODE(neg_im)->a = im;
    AST_NODE(neg_im)->aux = lex::LexTokenMinus;
    return cc::lowering_sequence(c, pre,
                                 cc::complex_node_new(c, vt, re, neg_im, 0));
}

uint32_t ast_builder_convert_vector(cc::Context *c, cc::AstQualifiedType t,
                                    uint32_t vector)
{
    return cc::vector_convert_node(c, t, vector, 0);
}

uint32_t ast_builder_atomic_load(cc::Context *c, cc::AstQualifiedType t,
                                 uint32_t pointer, uint32_t order)
{
    std::array<uint32_t, 2> arguments = {pointer, order};

    return cc::ast_builder_node(c, cc::AstNodeBuiltin, t, 0,
                                cc::ast_builder_list(c, arguments.data(), 2), 2,
                                cc::CcBuiltinAtomicLoadN, 0);
}

uint32_t ast_builder_integer(cc::Context *c, cc::AstQualifiedType t,
                             int64_t value)
{
    /* the constant's value as C keeps it, in 128 bits: an unsigned type's
       is the 64 bits zero-extended */
    int k = AST_TYPE_KIND(c, t);
    if (k == cc::AstTypeUnsignedLong || k == cc::AstTypeUnsignedLongLong ||
        k == cc::AstTypeUint128)
        return cc::node_integer_new(
            c, static_cast<I128>(static_cast<uint64_t>(value)), t, 0);
    return cc::node_integer_new(c, static_cast<I128>(value), t, 0);
}

uint32_t ast_builder_floating(cc::Context *c, cc::AstQualifiedType t,
                              double value)
{
    return cc::node_float_new(c, value, t, 0);
}

uint32_t ast_builder_floating_literal(cc::Context *c, cc::AstQualifiedType t,
                                      const char *spelling, size_t length)
{
    U128 q = common::softfloat_parse_with_precision(
        spelling, length, cc::float_precision_bits(c, t));
    if (cc::type_is_float128(c, t))
        return cc::node_float128_new(c, q, t, 0);
    return cc::node_float_new(c, common::softfloat_to_double(q), t, 0);
}

static uint32_t ast_builder_string_hash(const Cstr &s)
{
    return common::hash_bytes(s.s, static_cast<size_t>(s.n) * s.esz) ^
           (static_cast<uint32_t>(s.esz) << 24) ^ s.kind;
}

/* the slot of the table (index + 1, 0 empty) at which a literal with this hash is or goes */
static uint32_t *ast_builder_string_slot(cc::Context *c, const Cstr &want,
                                         uint32_t hash)
{
    uint32_t mask = c->str_table_size - 1;

    for (uint32_t k = hash & mask;; k = (k + 1) & mask) {
        uint32_t held = c->str_table[k];
        if (!held)
            return &c->str_table[k];
        const Cstr &o = c->strs[held - 1];
        if (o.n == want.n && o.esz == want.esz && o.kind == want.kind &&
            !memcmp(o.s, want.s, static_cast<size_t>(o.n) * o.esz))
            return &c->str_table[k];
    }
}

/* A literal of this content is one object per translation unit, as clang's: the same address wherever it is
   read (a constexpr pointer to "hello" copied to another constant), whether or not the linker merges strings. */
uint32_t ast_builder_string_data(cc::Context *c, const void *bytes,
                                 uint32_t count, uint8_t size, uint8_t kind)
{
    size_t n = static_cast<size_t>(count) * size;
    char *keep = static_cast<char *>(cc::heap_allocate(c, n));
    memcpy(keep, bytes, n);
    Cstr made = VCC_LITERAL(Cstr, keep, count, size, kind);
    uint32_t hash = ast_builder_string_hash(made);

    if (c->str_table_size < 2 * (c->nstr + 1)) {
        uint32_t *old = c->str_table;
        uint32_t old_size = c->str_table_size, grown = 1024;

        while (grown < 4 * (c->nstr + 1))
            grown *= 2;
        c->str_table = static_cast<uint32_t *>(
            cc::heap_allocate(c, grown * sizeof(uint32_t)));
        memset(c->str_table, 0, grown * sizeof(uint32_t));
        c->str_table_size = grown;
        for (uint32_t k = 0; k < old_size; k++)
            if (old[k])
                *ast_builder_string_slot(
                    c, c->strs[old[k] - 1],
                    ast_builder_string_hash(c->strs[old[k] - 1])) = old[k];
    }
    uint32_t *slot = ast_builder_string_slot(c, made, hash);
    if (*slot)
        return *slot - 1;
    uint32_t i = c->nstr++;
    c->strs[i] = made;
    *slot = i + 1;
    return i;
}

uint32_t ast_builder_string(cc::Context *c, cc::AstQualifiedType element,
                            const void *bytes, uint32_t count, uint8_t size,
                            uint8_t kind)
{
    uint32_t i = ast_builder_string_data(c, bytes, count, size, kind);
    uint32_t r = cc::node_new(c, cc::AstNodeString,
                              cc::type_array(c, element, count, 0), 0);
    c->nodes[r].a = i;
    c->nodes[r].flags = cc::AstNodeFlagLvalue;
    return r;
}

uint32_t ast_builder_string_index(const cc::Context *c, uint32_t node)
{
    return c->nodes[node].a;
}

bool ast_builder_integer_value(cc::Context *c, uint32_t node, uint64_t *value)
{
    cc::Value v;
    if (!cc::eval(c, node, &v) || v.kind != cc::CcValueInteger)
        return false;
    *value = static_cast<uint64_t>(v.i);
    return true;
}

uint32_t ast_builder_label(cc::Context *c, const char *name, size_t length)
{
    uint32_t l = c->nlabel++;

    memset(&c->labels[l], 0, sizeof(Label));
    c->labels[l].name = ast_builder_identifier(c, name, length);
    return l;
}

uint32_t ast_builder_label_define(cc::Context *c, uint32_t l,
                                  uint32_t statement)
{
    uint32_t n = cc::statement_new(c, cc::AstNodeLabel, 0, l, 0, statement);

    c->labels[l].defined = n;
    return n;
}

uint32_t ast_builder_label_address(cc::Context *c, uint32_t l)
{
    uint32_t r =
        cc::node_new(c, cc::AstNodeLabelAddress,
                     cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid)), 0);

    AST_NODE(r)->a = l;
    c->labels[l].addr_taken = 1;
    return r;
}

uint32_t ast_builder_label_reference(cc::Context *c, uint32_t l)
{
    if (!c->labels[l].addr_taken)
        return 0;
    return codegen::codegen_label_reference(l);
}

uint32_t ast_builder_label_address_taken(cc::Context *c, uint32_t l)
{
    c->labels[l].addr_taken = 1;
    return codegen::codegen_label_reference(l);
}

uint32_t ast_builder_goto_indirect(cc::Context *c, uint32_t address)
{
    return cc::statement_new(c, cc::AstNodeGotoIndirect, 0, address, 0, 0);
}

/* a string of c->strs for text, its index + 1 (as the C parser's asm
   strings are) */
static uint32_t ast_builder_asm_string(cc::Context *c,
                                       cc::AstBuilderAsmText text)
{
    char *keep = static_cast<char *>(cc::heap_allocate(c, text.length + 1));
    uint32_t i = c->nstr++;

    memcpy(keep, text.text, text.length);
    keep[text.length] = 0;
    c->strs[i] = VCC_LITERAL(Cstr, keep, (uint32_t)text.length + 1, 1,
                             lex::LexTokenString);
    return i + 1;
}

uint32_t ast_builder_asm(cc::Context *c, cc::AstBuilderAsmText tmpl,
                         bool is_volatile, bool is_inline, bool extended,
                         const cc::AstBuilderAsmOperand *operands,
                         uint32_t outputs, uint32_t count,
                         const cc::AstBuilderAsmText *clobbers,
                         uint32_t clobber_count, const uint32_t *labels,
                         uint32_t label_count)
{
    uint32_t ai = c->nasm++;
    AstAsmStatement *a = &c->asms[ai];

    memset(a, 0, sizeof(*a));
    a->tmpl = ast_builder_asm_string(c, tmpl);
    a->vol = is_volatile;
    a->inl = is_inline;
    a->extended = extended;
    a->nout = outputs;
    a->nin = count - outputs;
    a->ops = static_cast<AstAsmOperand *>(
        cc::heap_allocate(c, (count + 1) * sizeof(AstAsmOperand)));
    for (uint32_t i = 0; i < count; i++) {
        uint32_t name = 0;

        if (operands[i].name.text)
            name = ast_builder_identifier(c, operands[i].name.text,
                                          operands[i].name.length);
        a->ops[i] =
            VCC_LITERAL(AstAsmOperand, name,
                        ast_builder_asm_string(c, operands[i].constraint),
                        operands[i].expr, operands[i].type);
    }
    a->nclob = clobber_count;
    a->clob = static_cast<uint32_t *>(
        cc::heap_allocate(c, (clobber_count + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < clobber_count; i++)
        a->clob[i] = ast_builder_asm_string(c, clobbers[i]);
    a->nlabel = label_count;
    a->labels = static_cast<uint32_t *>(
        cc::heap_allocate(c, (label_count + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < label_count; i++)
        a->labels[i] = labels[i];
    return cc::statement_new(c, cc::AstNodeAsm, 0, ai, 0, 0);
}

void ast_builder_file_asm(cc::Context *c, cc::AstBuilderAsmText tmpl)
{
    c->tlasm[c->ntlasm++] = ast_builder_asm(c, tmpl, false, false, false,
                                            nullptr, 0, 0, nullptr, 0);
}

uint32_t ast_builder_case_range(cc::Context *c, int64_t lo, int64_t hi,
                                uint32_t s)
{
    uint32_t n =
        cc::statement_new(c, cc::AstNodeCase, 0, c->nipool, c->nipool + 1, s);

    c->ipool[c->nipool] = static_cast<I128>(lo);
    c->ipool[c->nipool + 1] = static_cast<I128>(hi);
    c->nipool += 2;
    return n;
}

uint32_t ast_builder_case(cc::Context *c, int64_t value, uint32_t s)
{
    return cc::ast_builder_case_range(c, value, value, s);
}

uint32_t ast_builder_end_catch_function(cc::Context *c)
{
    if (!c->eh_end_catch_sym)
        c->eh_end_catch_sym =
            ast_builder_runtime_function(c, "__cxa_end_catch", true);
    return c->eh_end_catch_sym;
}

uint32_t ast_builder_try(cc::Context *c, uint32_t body, uint32_t exception,
                         const cc::AstBuilderCatch *handlers, uint32_t count)
{
    cc::AstQualifiedType v = cc::ast_builder_type_basic(cc::AstTypeVoid);
    uint32_t depth = c->syms[exception].depth, items[1 + 2 * 64], n = 0,
             scope_items[2], block[1 + 4 * 64 + 4], m = 0;

    if (count > 64)
        return 0;
    cc::ast_builder_exceptions_ready(c, true);
    uint32_t end = cc::ast_builder_label(c, "", 0);
    uint32_t scope = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, "", 0,
        cc::ast_builder_type_basic(cc::AstTypeChar), cc::AstStorageAuto,
        cc::AstSymbolFlagUsed, depth);
    Attrs *a = ast_builder_attributes(c, scope);

    c->syms[exception].flags |= cc::AstSymbolFlagAddressTaken;
    items[n++] = exception;
    block[m++] = cc::ast_builder_node(c, cc::AstNodeDeclaration, v, exception,
                                      0, 0, 0, 0);
    scope_items[0] =
        cc::ast_builder_node(c, cc::AstNodeDeclaration, v, scope, 0, 0, 0, 0);
    scope_items[1] = body;
    std::array<uint32_t, 64> labels;

    for (uint32_t i = 0; i < count; i++) {
        labels[i] = cc::ast_builder_label(c, "", 0);
        items[n++] = handlers[i].type;
        items[n++] = labels[i];
    }
    a->catch_list = cc::ast_builder_list(c, items, n);
    a->catch_count = count;
    a->cleanup = exception;
    block[m++] =
        cc::ast_builder_node(c, cc::AstNodeBlock, v, 0,
                             cc::ast_builder_list(c, scope_items, 2), 2, 0, 0);
    block[m++] = cc::ast_builder_node(c, cc::AstNodeGoto, v, end, 0, 0, 0, 0);
    for (uint32_t i = 0; i < count; i++) {
        block[m++] =
            cc::ast_builder_label_define(c, labels[i], handlers[i].body);
        block[m++] =
            cc::ast_builder_node(c, cc::AstNodeGoto, v, end, 0, 0, 0, 0);
    }
    block[m++] = cc::ast_builder_label_define(
        c, end, cc::ast_builder_node(c, cc::AstNodeBlock, v, 0, 0, 0, 0, 0));
    return cc::ast_builder_node(c, cc::AstNodeBlock, v, 0,
                                cc::ast_builder_list(c, block, m), m, 0, 0);
}

uint32_t ast_builder_catch_filter(cc::Context *c, const uint32_t *types,
                                  uint32_t count)
{
    std::array<uint32_t, 1 + 64> items;

    if (count > 64)
        return 0;
    items[0] = count;
    for (uint32_t i = 0; i < count; i++)
        items[1 + i] = types[i];
    return AST_CATCH_FILTER | cc::ast_builder_list(c, items.data(), 1 + count);
}

bool ast_builder_exceptions_enabled(cc::Context *c)
{
    return c->o->eh != 0 || c->o->ms_eh != 0;
}

/* the Itanium run time's catch handlers, guards and terminate filters (not on the Microsoft ABI yet: EW3, EW4) */
bool ast_builder_exceptions_itanium(cc::Context *c)
{
    return c->o->eh != 0;
}

/* [ext:microsoft] exceptions on x86_64-pc-windows-msvc: only the throw-expression is lowered (doc/PLAN-msvc.md EW1) */
bool ast_builder_exceptions_ms(cc::Context *c)
{
    return c->o->ms_eh != 0;
}

bool ast_builder_has_popcount(cc::Context *c, uint32_t s)
{
    return !PP_IS_X86_64(c->o->target) ||
           x86_feature_has(cc::x86_features_get(c, s), X86_FEATURE_POPCNT);
}

uint32_t ast_builder_vector_bytes(cc::Context *c, uint32_t s)
{
    if (!PP_IS_X86_64(c->o->target))
        return 16;
    X86Features features = cc::x86_features_get(c, s);
    if (x86_feature_has(features, X86_FEATURE_AVX512F))
        return 64;
    if (x86_feature_has(features, X86_FEATURE_AVX))
        return 32;
    return 16;
}

uint32_t ast_builder_integer_vector_bytes(cc::Context *c, uint32_t s)
{
    if (!PP_IS_X86_64(c->o->target))
        return 16;
    X86Features features = cc::x86_features_get(c, s);
    if (x86_feature_has(features, X86_FEATURE_AVX512BW))
        return 64;
    if (x86_feature_has(features, X86_FEATURE_AVX2))
        return 32;
    if (x86_feature_has(features, X86_FEATURE_SSE2))
        return 16;
    return 0;
}

} // namespace cc
