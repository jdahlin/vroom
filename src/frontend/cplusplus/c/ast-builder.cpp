/* ast-builder.cpp: the AST of a translation unit built by another front end
   (include/frontend/cplusplus/c/ast-builder.h), through C's own constructors */
module;

#include <bit>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/literal.h"
#include "port/sync.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

Unit *ast_builder_open(pp::Context *p, const Options *o)
{
    Context *c = translation_unit_open(p, o);

    /* The builder is never inside a C scope, but what it builds is function
       bodies (a symbol it makes itself says its depth: ast_builder_symbol),
       and the builtins it calls (x86's pmovmskb128, ...) make their scratch
       variables with cc_symbol_new, at the scope's depth: at 0 such a variable
       is a file-scope one, a static in .bss that every thread shared.  A
       local one is at depth 1. */
    c->depth = 1;
    c->from_ast_builder = true;
    return c;
}

void ast_builder_floating_environment(Unit *unit)
{
    unit->floating_environment = true;
}

Ast *ast_builder_ast(Unit *unit)
{
    return unit;
}

void ast_builder_unit_symbols_build(Unit *unit)
{
    Context *c = context_of(unit);
    auto *table = static_cast<UnitSymbol *>(
        heap_allocate(c, static_cast<size_t>(c->nsym) * sizeof(UnitSymbol)));
    for (uint32_t s = 0; s < c->nsym; s++) {
        const Sym &y = c->syms[s];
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

bool ast_builder_psabi_wanted(Unit *unit, AstQualifiedType t)
{
    Context *c = context_of(unit);
    return (c->o->target == pp::PpLinuxX8664) && type_is_vector(c, t) &&
           type_size(c, t) > 16;
}

void ast_builder_psabi_site(Unit *unit, PsabiSiteKind kind, uint32_t key,
                            uint32_t location)
{
    Context *c = context_of(unit);
    psabi_site_note(c, kind, key, location);
}

/* whether the same call (caller, location, type, result) is among the sites,
   each of which is looked at once */
static bool psabi_call_noted(Context *c, uint32_t caller, uint32_t location,
                             AstQualifiedType t, bool result)
{
    /* the sites noted since (newest first, down to the last seen) */
    for (const PsabiSite *s = c->psabi_sites; s && s != c->psabi_calls_seen;
         s = s->next)
        if (s->kind == PsabiSiteKind::DirectCall)
            c->psabi_calls.insert({.caller = s->key,
                                   .location = s->loc,
                                   .type = s->type,
                                   .result = s->result});
    c->psabi_calls_seen = c->psabi_sites;
    return c->psabi_calls.contains(
        {.caller = caller, .location = location, .type = t, .result = result});
}

void ast_builder_psabi_call(Unit *unit, uint32_t caller, uint32_t callee,
                            uint32_t location, AstQualifiedType t, bool result)
{
    Context *c = context_of(unit);
    /* (a function built again, for its flags, notes its calls again) */
    if (psabi_call_noted(c, caller, location, t, result))
        return;
    psabi_site_note(c, PsabiSiteKind::DirectCall, caller, location);
    c->psabi_sites->callee = callee;
    c->psabi_sites->type = t;
    c->psabi_sites->result = result;
}

void ast_builder_psabi_reporter(Unit *unit,
                                bool (*report)(void *context, uint32_t location,
                                               const char *text),
                                void *context)
{
    unit->psabi_report = report;
    unit->psabi_context = context;
}

bool ast_builder_warns_of_frames(const Unit *unit)
{
    return unit->o->frame_size_limited != 0;
}

void ast_builder_frame_site(Unit *unit, uint32_t s, uint32_t location,
                            std::string_view name)
{
    Context *c = context_of(unit);
    auto *site = static_cast<FrameSite *>(heap_allocate(c, sizeof(FrameSite)));
    auto *kept = static_cast<char *>(heap_allocate(c, name.size() + 1));

    memcpy(kept, name.data(), name.size());
    kept[name.size()] = 0;
    *site = {.symbol = s,
             .location = location,
             .name = kept,
             .next = unit->frame_sites};
    unit->frame_sites = site;
}

void ast_builder_close(Unit *unit)
{
    Context *c = context_of(unit);
    translation_unit_close(c);
}

static uint32_t ast_builder_identifier(Context *c, const char *name,
                                       size_t length);

/* ---- types ---- */

AstQualifiedType ast_builder_type_basic(AstTypeKind kind)
{
    return type_basic(kind);
}

AstQualifiedType ast_builder_type_qualified(Unit *unit, AstQualifiedType t,
                                            int qualifiers)
{
    Context *c = context_of(unit);
    return type_qualify(c, t, qualifiers);
}

AstQualifiedType ast_builder_type_pointer(Unit *unit, AstQualifiedType to)
{
    Context *c = context_of(unit);
    return type_pointer(c, to);
}

AstQualifiedType ast_builder_type_atomic(Unit *unit, AstQualifiedType value)
{
    Context *c = context_of(unit);
    return type_atomic_of(c, value);
}

AstQualifiedType ast_builder_type_complex(Unit *unit, AstQualifiedType element)
{
    Context *c = context_of(unit);
    return type_complex(c, element);
}

AstQualifiedType ast_builder_type_ext_vector(Unit *unit,
                                             AstQualifiedType element,
                                             uint64_t count)
{
    Context *c = context_of(unit);
    /* clang: a vector of bool holds a bit per element (as declaration.cpp) */
    bool bits = type_kind(c, element) == AstTypeKind::Bool;
    uint64_t bytes = count * type_size(c, element);
    if (bits)
        bytes = (count + 7) / 8;
    uint64_t size = 1;
    while (size < bytes)
        size <<= 1;
    Ctype v = *type_at(c, type_vector(c, element, static_cast<uint32_t>(size)));
    v.ext = static_cast<uint16_t>(count);
    if (bits) {
        v.n = static_cast<uint32_t>(count);
        if (target_is_x86_64(c))
            v.align = static_cast<uint32_t>(size);
    }
    return ast_qualified_type(type_intern(c, &v), 0);
}

AstQualifiedType ast_builder_type_vector(Unit *unit, AstQualifiedType element,
                                         uint64_t count)
{
    Context *c = context_of(unit);
    return type_vector(c, element,
                       static_cast<uint32_t>(count * type_size(c, element)));
}

AstQualifiedType ast_builder_type_array(Unit *unit, AstQualifiedType element,
                                        uint64_t count, bool known)
{
    Context *c = context_of(unit);
    if (!known)
        return type_array(c, element, 0, AstTypeFlagIncomplete);
    return type_array(c, element, count, 0);
}

AstQualifiedType ast_builder_type_vla(Unit *unit, AstQualifiedType element,
                                      uint32_t size)
{
    Context *c = context_of(unit);
    return type_vla(c, element, size);
}

AstQualifiedType ast_builder_type_function(Unit *unit, AstQualifiedType result,
                                           const AstQualifiedType *parameters,
                                           uint32_t count, bool variadic)
{
    Context *c = context_of(unit);
    int flags = 0;

    if (variadic)
        flags = AstTypeFlagVariadic;
    return type_function(c, result, parameters, count, flags);
}

AstQualifiedType ast_builder_type_ptrdiff(Unit *unit)
{
    return unit->t_ptrdiff;
}

AstQualifiedType ast_builder_type_va_list(Unit *unit)
{
    return unit->t_valist;
}

AstQualifiedType ast_builder_type_va_list_tag(Unit *unit)
{
    Context *c = context_of(unit);
    return ast_qualified_type(c->types.tags[c->valist_tag].ty, 0);
}

uint64_t ast_builder_type_size(Unit *unit, AstQualifiedType t)
{
    Context *c = context_of(unit);
    return type_size(c, t);
}

AstQualifiedType ast_builder_type_record(Unit *unit, const char *name,
                                         size_t length, bool is_union)
{
    Context *c = context_of(unit);
    uint32_t ti =
        tag_new(c, is_union ? AstTypeKind::Union : AstTypeKind::Struct,
                ast_builder_identifier(c, name, length), 0);

    return ast_qualified_type(c->types.tags[ti].ty, 0);
}

void ast_builder_type_record_complete(
    Unit *unit, AstQualifiedType record, const AstQualifiedType *fields,
    const char *const *names, const size_t *lengths, const uint32_t *aligned,
    const uint8_t *packed, const int32_t *widths, uint32_t count)
{
    Context *c = context_of(unit);
    Tag *r = &c->types.tags[type_at(c, record)->aux];

    r->nfield = count;
    r->f = static_cast<Field *>(
        heap_allocate(c, (count ? count : 1) * sizeof(Field)));
    memset(r->f, 0, (count ? count : 1) * sizeof(Field));
    for (uint32_t i = 0; i < count; i++) {
        r->f[i].ty = fields[i];
        r->f[i].name = ast_builder_identifier(c, names[i], lengths[i]);
        if (widths && widths[i] >= 0) {
            r->f[i].bitfield = 1;
            r->f[i].width = static_cast<uint16_t>(widths[i]);
        }
    }
    r->flags |= AstRecordFlagComplete;
    layout_record(c, r, aligned, packed);
}

void ast_builder_type_record_aligned(Unit *unit, AstQualifiedType record,
                                     uint32_t alignment)
{
    unit->types.tags[type_at(unit, record)->aux].maxalign = alignment;
}

void ast_builder_type_record_in_memory(Unit *unit, AstQualifiedType record)
{
    unit->types.tags[type_at(unit, record)->aux].flags |=
        AstRecordFlagCallsInMemory;
}

void ast_builder_type_record_no_data(Unit *unit, AstQualifiedType record)
{
    unit->types.tags[type_at(unit, record)->aux].flags |= AstRecordFlagNoData;
}

uint64_t ast_builder_type_record_bit_offset(Unit *unit, AstQualifiedType record,
                                            uint32_t field)
{
    return unit->types.tags[type_at(unit, record)->aux].f[field].off;
}

void ast_builder_type_record_set_offset(Unit *unit, AstQualifiedType record,
                                        uint32_t field, uint64_t bit_offset)
{
    unit->types.tags[type_at(unit, record)->aux].f[field].off = bit_offset;
}

void ast_builder_type_record_set_size(Unit *unit, AstQualifiedType record,
                                      uint64_t size, uint32_t align)
{
    unit->types.tags[type_at(unit, record)->aux].size = size;
    unit->types.tags[type_at(unit, record)->aux].align = align;
    type_at(unit, record)->size = size;
    type_at(unit, record)->align = align;
}

/* ---- symbols ---- */

/* an interned identifier of a name that need not outlive the call */
static uint32_t ast_builder_identifier(Context *c, const char *name,
                                       size_t length)
{

    if (!length)
        return 0;
    char *padded = static_cast<char *>(heap_allocate(c, length + 17));
    memcpy(padded, name, length);
    memset(padded + length, 0, 17);
    return port::intern_copy(padded, length);
}

uint32_t ast_builder_symbol(Unit *unit, AstSymbolKind kind, const char *name,
                            size_t length, AstQualifiedType t,
                            AstStorageClass storage, uint32_t flags,
                            uint32_t depth)
{
    Context *c = context_of(unit);
    uint32_t s =
        symbol_new(c, kind, ast_builder_identifier(c, name, length), t, 0);

    c->syms[s].sc = storage;
    c->syms[s].flags = flags;
    c->syms[s].depth = depth;
    return s;
}

/* the symbol's attribute record, made at its first use */
static Attrs *ast_builder_attributes(Context *c, uint32_t s)
{
    if (!c->syms[s].attrs) {
        c->syms[s].attrs = c->nattr++;
        memset(&c->attr[c->syms[s].attrs], 0, sizeof(Attrs));
    }
    return &c->attr[c->syms[s].attrs];
}

void ast_builder_symbol_constructor(Unit *unit, uint32_t s)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->constructor = 1;
}

void ast_builder_symbol_start_order(Unit *unit, uint32_t s, uint32_t place)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->start_order = place;
}

void ast_builder_symbol_destructor(Unit *unit, uint32_t s)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->destructor = 1;
}

void ast_builder_symbol_retype(Unit *unit, uint32_t s, AstQualifiedType type)
{
    unit->syms[s].ty = type;
}

void ast_builder_symbol_priority(Unit *unit, uint32_t s, uint32_t priority)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->prio = static_cast<uint16_t>(priority);
}

void ast_builder_symbol_cleanup(Unit *unit, uint32_t s, uint32_t function)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->cleanup = function;
    ast_builder_exceptions_ready(c, true); /* (the builder's users are C++) */
    c->syms[function].flags |= AstSymbolFlagReferenced | AstSymbolFlagUsed;
}

void ast_builder_symbol_keep(Unit *unit, uint32_t s)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->used = 1;
    /* (codegen's roots are the top-level symbols, a block's static too) */
    if (c->syms[s].depth)
        ast_builder_toplevel(c, s);
}

void ast_builder_symbol_with_function(Unit *unit, uint32_t s, uint32_t function)
{
    Context *c = context_of(unit);
    ast_builder_symbol_keep(c, s);
    ast_builder_attributes(c, s)->emit_owner = function;
}

/* a string of the symbol's attributes: its index + 1 */
static uint32_t ast_builder_attribute_string(Context *c, const char *name,
                                             size_t length)
{
    char *keep = static_cast<char *>(heap_allocate(c, length + 1));
    uint32_t i = c->nstr++;

    memcpy(keep, name, length);
    keep[length] = 0;
    c->strs[i] = VCC_LITERAL(Cstr, keep, (uint32_t)length + 1, 1,
                             (uint8_t)lex::LexTokenString);
    return i + 1;
}

void ast_builder_symbol_assembler_name(Unit *unit, uint32_t s, const char *name,
                                       size_t length)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->asmname =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_debug_name(Unit *unit, uint32_t s, const char *name,
                                   size_t length)
{
    Context *c = context_of(unit);
    if (c->describe_location) /* (-g) */
        ast_builder_attributes(c, s)->debug_name =
            ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_debug_kind(Unit *unit, uint32_t s, AstDebugKind kind)
{
    Context *c = context_of(unit);
    if (c->describe_location) /* (-g) */
        ast_builder_attributes(c, s)->debug_kind = kind;
}

void ast_builder_type_record_debug_kind(Unit *unit, AstQualifiedType record,
                                        uint32_t field, AstDebugKind kind,
                                        AstQualifiedType base)
{
    unit->types.tags[type_at(unit, record)->aux].f[field].debug_kind = kind;
    unit->types.tags[type_at(unit, record)->aux].f[field].debug_base = base;
}

void ast_builder_symbol_debug_scope(Unit *unit, uint32_t s, const char *scope,
                                    size_t length)
{
    Context *c = context_of(unit);
    if (c->describe_location && length) /* (-g) */
        ast_builder_attributes(c, s)->debug_scope =
            ast_builder_attribute_string(c, scope, length);
}

void ast_builder_type_record_debug_name(Unit *unit, AstQualifiedType record,
                                        const char *name, size_t length,
                                        const char *scope, size_t scope_length)
{
    Context *c = context_of(unit);

    if (!c->describe_location) /* (-g) */
        return;
    Tag *r = &c->types.tags[type_at(c, record)->aux];
    if (length)
        r->debug_name = ast_builder_attribute_string(c, name, length);
    if (scope_length)
        r->debug_scope = ast_builder_attribute_string(c, scope, scope_length);
}

void ast_builder_symbol_debug_type(Unit *unit, uint32_t s, AstQualifiedType t)
{
    Context *c = context_of(unit);
    if (c->describe_location && t) /* (-g) */
        ast_builder_attributes(c, s)->debug_type = t;
}

void ast_builder_type_record_debug_type(Unit *unit, AstQualifiedType record,
                                        uint32_t field, AstQualifiedType t)
{
    unit->types.tags[type_at(unit, record)->aux].f[field].debug_type = t;
}

AstQualifiedType ast_builder_type_debug_enum(Unit *unit, const char *name,
                                             size_t length, const char *scope,
                                             size_t scope_length,
                                             AstQualifiedType underlying,
                                             const uint32_t *enumerators,
                                             uint32_t count, bool scoped)
{
    Context *c = context_of(unit);
    uint32_t ti = tag_new(c, AstTypeKind::Enum, 0, 0);
    Tag *r = &c->types.tags[ti];
    AstQualifiedType t = ast_qualified_type(r->ty, 0);

    type_at(c, t)->base = underlying;
    type_at(c, t)->size = type_at(c, underlying)->size;
    type_at(c, t)->align = type_at(c, underlying)->align;
    r->enums = ast_builder_list(c, enumerators, count);
    r->nenum = count;
    r->flags |= AstRecordFlagComplete;
    if (scoped)
        r->flags |= AstRecordFlagEnumScoped;
    ast_builder_type_record_debug_name(c, t, name, length, scope, scope_length);
    return t;
}

uint32_t ast_builder_debug_enumerator(Unit *unit, const char *name,
                                      size_t length, int64_t value)
{
    Context *c = context_of(unit);
    uint32_t s = symbol_new(c, AstSymbolKind::Enumerator,
                            ast_builder_identifier(c, name, length), 0, 0);

    c->syms[s].val = value;
    return s;
}

void ast_builder_symbol_debug_class(Unit *unit, uint32_t s,
                                    AstQualifiedType record)
{
    Context *c = context_of(unit);
    if (c->describe_location) /* (-g) */
        ast_builder_attributes(c, s)->debug_class = record;
}

void ast_builder_type_record_debug_virtual_bases(Unit *unit,
                                                 AstQualifiedType record,
                                                 const uint32_t *pairs,
                                                 uint32_t count)
{
    Tag *r = &unit->types.tags[type_at(unit, record)->aux];

    r->debug_virtual_bases = ast_builder_list(unit, pairs, 2 * count);
    r->debug_virtual_base_count = count;
}

AstQualifiedType ast_builder_type_debug_character(Unit *unit, const char *name,
                                                  size_t length,
                                                  AstQualifiedType underlying)
{
    AstQualifiedType t = ast_builder_type_debug_enum(unit, name, length, "", 0,
                                                     underlying, {}, 0, false);

    unit->types.tags[type_at(unit, t)->aux].flags |= AstRecordFlagCharacter;
    return t;
}

uint32_t ast_builder_debug_string(Unit *unit, const char *text, size_t length)
{
    return ast_builder_attribute_string(context_of(unit), text, length);
}

void ast_builder_type_record_debug_children(Unit *unit, AstQualifiedType record,
                                            const AstDebugChild *children,
                                            uint32_t count)
{
    Tag *r = &unit->types.tags[type_at(unit, record)->aux];

    common::Owned<common::vector<uint32_t>> list;
    for (const AstDebugChild &child : common::vspan(children, count))
        for (uint32_t word : std::bit_cast<AstDebugChildWords>(child))
            list.push_back(word);
    r->debug_children = ast_builder_list(unit, list.data(), list.size());
    r->debug_child_count = count;
}

void ast_builder_symbol_debug_owner(Unit *unit, uint32_t s, uint32_t function)
{
    Context *c = context_of(unit);
    if (c->describe_location && function) /* (-g) */
        ast_builder_attributes(c, s)->debug_owner = function;
}

void ast_builder_symbol_alias(Unit *unit, uint32_t s, const char *name,
                              size_t length, bool is_ifunc)
{
    Context *c = context_of(unit);
    Attrs *attributes = ast_builder_attributes(c, s);
    attributes->alias = ast_builder_attribute_string(c, name, length);
    attributes->ifunc = is_ifunc;
}

void ast_builder_symbol_comdat(Unit *unit, uint32_t s, const char *name,
                               size_t length)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->comdat =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_section(Unit *unit, uint32_t s, const char *name,
                                size_t length)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->section =
        ast_builder_attribute_string(c, name, length);
}

void ast_builder_symbol_wasm_names(Unit *unit, uint32_t s,
                                   std::string_view import_module,
                                   std::string_view import_name,
                                   std::string_view export_name)
{
    Context *c = context_of(unit);
    Attrs *attributes = ast_builder_attributes(c, s);

    if (import_module.data())
        attributes->import_module = ast_builder_attribute_string(
            c, import_module.data(), import_module.size());
    if (import_name.data())
        attributes->import_name = ast_builder_attribute_string(
            c, import_name.data(), import_name.size());
    if (export_name.data())
        attributes->export_name = ast_builder_attribute_string(
            c, export_name.data(), export_name.size());
}

void ast_builder_symbol_visibility(Unit *unit, uint32_t s, const char *name,
                                   size_t length)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->visibility =
        ast_builder_attribute_string(c, name, length);
}

/* s among the symbols that code generation starts from, once */
static void ast_builder_toplevel_ensure(Context *c, uint32_t s)
{
    for (uint32_t i = 0; i < c->ntoplevel; i++)
        if (c->toplevel[i] == s)
            return;
    ast_builder_toplevel(c, s);
}

void ast_builder_symbol_globalize(Unit *unit, uint32_t s, const char *name,
                                  size_t length)
{
    Context *c = context_of(unit);
    ast_builder_symbol_assembler_name(c, s, name, length);
    ast_builder_symbol_visibility(c, s, "hidden", 6);
    ast_builder_attributes(c, s)->emit_owner = 0;
    c->syms[s].sc = AstStorageClass::None;
    c->syms[s].depth = 0;
    /* (without static, C's inline would leave the definition to others) */
    c->syms[s].flags &= ~cc::AstSymbolFlagGnuInline;
    c->syms[s].flags |= cc::AstSymbolFlagExternalDeclaration;
    ast_builder_toplevel_ensure(c, s);
}

void ast_builder_symbol_emit_always(Unit *unit, uint32_t s)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->emit_owner = 0;
    ast_builder_attributes(c, s)->used = 1;
    ast_builder_toplevel_ensure(c, s);
}

void ast_builder_symbol_target(Unit *unit, uint32_t s, const char *features,
                               size_t length)
{
    Context *c = context_of(unit);
    /* (clang takes white space around a feature, as its headers write) */
    uint32_t string = ast_builder_attribute_string(c, features, length);
    /* const_cast: the copy just made in the heap of this unit */
    char *packed = const_cast<char *>(c->strs[string - 1].s), *to = packed;
    for (const char *from = packed; *from; from++)
        if (*from != ' ')
            *to++ = *from;
    *to = 0;
    x86_target_attribute_parse(c, ast_builder_attributes(c, s), string, 0);
}

void ast_builder_symbol_align(Unit *unit, uint32_t s, uint32_t alignment)
{
    common::keep_max(unit->syms[s].align, alignment);
}

void ast_builder_symbol_imported(Unit *unit, uint32_t s)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->dll = CcDllimport;
}

void ast_builder_symbol_attribute_flags_add(Unit *unit, uint32_t s,
                                            uint32_t flags)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->flags |= flags;
}

void ast_builder_symbol_tls_model(Unit *unit, uint32_t s, TlsModel model)
{
    Context *c = context_of(unit);
    ast_builder_attributes(c, s)->tlsmodel = model;
}

TlsModel ast_builder_symbol_tls_model(const Unit *unit, uint32_t s)
{
    return unit->attr[unit->syms[s].attrs].tlsmodel;
}

static uint32_t ast_builder_runtime_function(Context *c, const char *name,
                                             bool pointer_parameter,
                                             bool returns_pointer = false)
{
    AstQualifiedType p =
        ast_builder_type_pointer(c, ast_builder_type_basic(AstTypeKind::Void));
    AstQualifiedType result = ast_builder_type_basic(AstTypeKind::Void);
    uint32_t count = 0;

    if (pointer_parameter)
        count = 1;
    if (returns_pointer)
        result = p;
    AstQualifiedType t = ast_builder_type_function(c, result, &p, count, false);
    uint32_t s =
        ast_builder_symbol(c, AstSymbolKind::Function, name, strlen(name), t,
                           AstStorageClass::Extern,
                           AstSymbolFlagReferenced | AstSymbolFlagUsed, 0);

    return s;
}

const Options *ast_builder_options(const Unit *unit)
{
    return unit->o;
}

void ast_builder_exception_symbols(const Unit *unit, uint32_t *personality,
                                   uint32_t *begin_catch, uint32_t *terminate)
{
    *personality = unit->eh_personality_sym;
    *begin_catch = unit->eh_begin_catch_sym;
    *terminate = unit->eh_terminate_sym;
}

void ast_builder_exceptions_ready(Unit *unit, bool cxx)
{
    Context *c = context_of(unit);
    if (!c->o->eh && !c->o->ms_eh)
        return;
    if (c->eh_resume_sym && (c->o->ms_eh || !cxx || c->eh_begin_catch_sym))
        return;
    if (!c->eh_resume_sym)
        c->eh_resume_sym =
            ast_builder_runtime_function(c, "_Unwind_Resume", true);
    /* (a TU that began with C's cleanups and gets a try block: C++'s personality from here on, the one
       the unit's tail names; C's cannot match a catch type) */
    if (c->o->ms_eh) {
        /* [ext:microsoft_seh] the handler named by .seh_handler, and the resume
           that ends a cleanup (vccrt); C++ calls its own of runtime/seh-handler.c */
        c->eh_terminate_sym = ast_builder_runtime_function(c, "abort", false);
        c->eh_personality = "__vccxx_handler";
        c->eh_personality_sym =
            ast_builder_runtime_function(c, c->eh_personality, false);
    } else if (cxx) {
        c->eh_begin_catch_sym =
            ast_builder_runtime_function(c, "__cxa_begin_catch", true, true);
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

void ast_builder_exceptions_ready_with(Unit *unit, uint32_t personality)
{
    Context *c = context_of(unit);
    const std::string_view name = ast_builder_symbol_name(c, personality);
    auto *kept = static_cast<char *>(heap_allocate(c, name.size() + 1));
    memcpy(kept, name.data(), name.size());
    kept[name.size()] = 0;
    c->eh_personality = kept;
    c->eh_personality_sym = personality;
    /* (only the tail of the unit's text names it) */
    ast_builder_symbol_keep(c, personality);
    if (!c->eh_resume_sym)
        c->eh_resume_sym =
            ast_builder_runtime_function(c, "_Unwind_Resume", true);
}

void ast_builder_symbol_flags_add(Unit *unit, uint32_t s, uint32_t flags)
{
    unit->syms[s].flags |= flags;
}

void ast_builder_symbol_weak(Unit *unit, uint32_t s)
{
    unit->syms[s].flags |= AstSymbolFlagWeak;
    ast_builder_attributes(context_of(unit), s)->weak = 1;
}

void ast_builder_symbol_purity(Unit *unit, uint32_t s, bool is_const)
{
    uint8_t &pure = ast_builder_attributes(context_of(unit), s)->pure;
    pure = 1;
    if (is_const)
        pure = 2;
}

void ast_builder_symbol_preserve(Unit *unit, uint32_t s, AstPreserve preserve)
{
    Context *c = context_of(unit);
    Attrs a = {};

    a.preserve = preserve;
    attribute_apply_symbol(c, &c->syms[s], &a);
}

void ast_builder_symbol_raw_data(Unit *unit, uint32_t s, const uint8_t *bytes,
                                 uint32_t size,
                                 const RawRelocation *relocations,
                                 uint32_t relocation_count, uint32_t before)
{
    Context *c = context_of(unit);
    auto *kept = static_cast<RawData *>(heap_allocate(c, sizeof(RawData)));
    auto *data = static_cast<uint8_t *>(heap_allocate(c, size));
    auto *moves = static_cast<RawRelocation *>(
        heap_allocate(c, sizeof(RawRelocation) * relocation_count));
    /* (an empty array's data has no bytes: a null pointer to memcpy is
       undefined) */
    if (size)
        memcpy(data, bytes, size);
    if (relocation_count)
        memcpy(moves, relocations, sizeof(RawRelocation) * relocation_count);
    *kept = {.bytes = data,
             .size = size,
             .relocations = moves,
             .relocation_count = relocation_count,
             .before = before};
    c->syms[s].raw = kept;
}

bool ast_builder_data(const Unit *unit, uint32_t r, RawData *out)
{
    constexpr uint32_t index_bits = 28;
    if (r >> index_bits) {
        const uint32_t i = r & ((1u << index_bits) - 1);
        if (r != ast_reference_string(i) || i >= unit->nstr)
            return false;
        const Cstr &s = unit->strs[i];
        *out = {.bytes = static_cast<const uint8_t *>(
                    static_cast<const void *>(s.s)),
                .size = s.n * s.esz,
                .relocations = {},
                .relocation_count = 0};
        return true;
    }
    if (r >= unit->nsym || !unit->syms[r].raw)
        return false;
    *out = *unit->syms[r].raw;
    return true;
}

std::string_view ast_builder_symbol_name(const Unit *unit, uint32_t s)
{
    if (s >= unit->nsym)
        return {};
    int length = 0;
    const char *text = identifier_name(unit->syms[s].name, &length);
    return {text, static_cast<size_t>(length)};
}

void ast_builder_symbol_define(Unit *unit, uint32_t s,
                               const uint32_t *parameters, uint32_t count,
                               uint32_t location)
{
    unit->syms[s].definition = {.parameters =
                                    ast_builder_list(unit, parameters, count),
                                .parameter_count = count,
                                .location = 0,
                                .defined = true};
    if (unit->describe_location)
        unit->syms[s].definition.location = location;
    unit->syms[s].flags |= AstSymbolFlagDefined;
}

void ast_builder_symbol_make_static(Unit *unit, uint32_t s)
{
    unit->syms[s].sc = AstStorageClass::Static;
    unit->syms[s].flags &=
        ~static_cast<uint32_t>(AstSymbolFlagGlobal | AstSymbolFlagUsed);
}

bool ast_builder_symbol_is_defined(Unit *unit, uint32_t s)
{
    return unit->syms[s].definition.defined;
}

void ast_builder_symbol_define_as(Unit *unit, uint32_t s, uint32_t like)
{
    unit->syms[s].definition = unit->syms[like].definition;
    unit->syms[s].flags |= AstSymbolFlagDefined;
}

HackUnit ast_builder_hack(Unit *unit)
{
    return {static_cast<uint32_t>(unit->nsym), static_cast<uint32_t>(unit->nstr), static_cast<uint32_t>(unit->ntoplevel), &unit->toplevel[0]};
}
bool ast_builder_hack_variable(const Unit *unit, uint32_t s)
{
    return unit->syms[s].kind == AstSymbolKind::Variable;
}
void ast_builder_toplevel(Unit *unit, uint32_t s)
{
    unit->toplevel[unit->ntoplevel++] = s;
}

/* ---- nodes ---- */

void ast_builder_location_describer(
    Unit *unit,
    bool (*describe)(void *context, uint32_t location, const char **name,
                     uint32_t *line, uint32_t *column),
    void *context)
{
    unit->describe_location = describe;
    unit->describe_location_context = context;
}

bool ast_builder_debugging(Unit *unit)
{
    return !!unit->describe_location;
}

uint32_t ast_builder_location(Unit *unit, uint32_t location)
{
    Context *c = context_of(unit);
    uint32_t previous = c->builder_location;

    if (c->describe_location)
        c->builder_location = location;
    return previous;
}

uint32_t ast_builder_node(Unit *unit, AstNodeKind op, AstQualifiedType t,
                          uint32_t a, uint32_t b, uint32_t c_, uint16_t aux,
                          uint8_t flags)
{
    Context *c = context_of(unit);
    uint32_t n = node_new(c, op, t, c->builder_location);

    c->nodes[n].a = a;
    c->nodes[n].b = b;
    c->nodes[n].c = c_;
    c->nodes[n].aux = aux;
    c->nodes[n].flags = flags;
    return n;
}

uint32_t ast_builder_list(Unit *unit, const uint32_t *items, uint32_t count)
{
    Context *c = context_of(unit);
    IdList l;

    id_list_init(c, &l);
    for (auto item : common::vspan(items, count))
        id_list_append(&l, item);
    return id_list_freeze(c, &l);
}

/* a builtin the table's own node is (a library builtin is a call of the
   library function: not one) */
/* the builtin table's rows by name, the first of each name that is not a
   library builtin: the C++ parser asks for every name it classifies, and a
   scan of the table (strlen of each row) was 3% of a V8 TU */
static common::unordered_map<common::StringKey, uint32_t>
    ast_builder_builtin_names;
static port::Once ast_builder_builtin_names_once = PORT_ONCE_INIT;

static void ast_builder_builtin_names_init()
{
    const Builtin *table = builtin_table_get();
    for (uint32_t i = 0; table[i].name; i++)
        if (table[i].id != BuiltinId::Library)
            ast_builder_builtin_names.try_emplace(
                common::string_key(table[i].name, static_cast<uint32_t>(
                                                      strlen(table[i].name))),
                i);
}

static const Builtin *ast_builder_builtin(const char *name, size_t length)
{
    if (length >= UINT32_MAX)
        return {};
    port::once(&ast_builder_builtin_names_once, ast_builder_builtin_names_init);
    auto row = ast_builder_builtin_names.find(
        common::string_key(name, static_cast<uint32_t>(length)));
    if (row == ast_builder_builtin_names.end())
        return {};
    return &builtin_table_get()[row->second];
}

const char *ast_builder_builtin_signature(const char *name, size_t length)
{
    const Builtin *b = ast_builder_builtin(name, length);
    if (b) {
        return b->sig;
    }
    return {};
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
    *signature = builtin_library_signature(full.data(), &enc);
    if (!*signature)
        return false;
    *clang_encoding = enc != 0;
    memcpy(full.data(), "__builtin_", 10);
    memcpy(full.data() + 10, name, length);
    *symbol = library_builtin_symbol(full.data(), length + 10);
    return true;
}

bool ast_builder_symbol_has_x86_feature(const Unit *unit, uint32_t symbol,
                                        const char *name)
{
    int bit = x86_feature_find(name);
    return bit >= 0 && x86_feature_has(x86_features_get(unit, symbol),
                                       static_cast<unsigned>(bit));
}

bool ast_builder_x86_features_within(const Unit *unit, uint32_t callee,
                                     uint32_t caller)
{
    return x86_features_subset(x86_features_get(unit, callee),
                               x86_features_get(unit, caller));
}

bool ast_builder_atomic_shape(const char *name, size_t length, int *written,
                              int *result)
{
    const Builtin *b = ast_builder_builtin(name, length);
    if (!b || !builtin_is_atomic(b))
        return false;
    builtin_atomic_shape(b, written, result);
    return true;
}

uint32_t ast_builder_builtin_call(Unit *unit, const char *name, size_t length,
                                  AstQualifiedType t, const uint32_t *args,
                                  uint32_t count)
{
    Context *c = context_of(unit);
    const Builtin *b = ast_builder_builtin(name, length);
    if (!b)
        return 0;
    /* a builtin with a C body: the body's tree */
    if (b->body) {
        const struct BodyBinding *k = builtin_body_find(c, b);

        if (k)
            return builtin_body_apply(c, k, b, args, count, 0);
    }
    /* an __atomic_*, __sync_* or __c11_atomic_* call: the conversions of
       the parsed call, then its node (the C++ front end has checked the
       arguments) */
    if (builtin_is_atomic(b)) {
        IdList atomic;
        id_list_init(c, &atomic);
        for (auto arg : common::vspan(args, count))
            id_list_append(&atomic, arg);
        return builtin_atomic_apply(c, b, &atomic, 0);
    }
    /* the lock-free queries: constants where the size decides, else the
       runtime call */
    if (b->id == BuiltinId::AtomicLockFree) {
        IdList query;
        id_list_init(c, &query);
        for (auto arg : common::vspan(args, count))
            id_list_append(&query, arg);
        return builtin_atomic_lock_free_apply(c, b, &query, 0);
    }
    /* the typed overflow builtins (__builtin_sadd_overflow, ...): the
       operands converted to the parameters' types, as the parsed call does
       (the C++ front end has checked the arguments' types) */
    if ((b->id == BuiltinId::AddOverflow || b->id == BuiltinId::SubOverflow ||
         b->id == BuiltinId::MulOverflow) &&
        b->sig[1] != '.' && count == 3) {
        const Ctype *f = type_at(c, builtin_type(c, b));
        IdList typed;
        id_list_init(c, &typed);
        for (uint32_t i = 0; i < count; i++) {
            uint32_t a = args[i];
            if (i < 2)
                a = conversion_apply(c, a, c->types.params[f->aux + i]);
            id_list_append(&typed, a);
        }
        return builtin_node_new(c, b->id, t, 0, &typed);
    }
    /* the parser's tree of conditionals, as for C */
    if (b->id == BuiltinId::Fpclassify && count == 6)
        return fpclassify_build(c, args, 0);
    /* the generic bit counts: the operand's precision, lowered from the
       nodes as for C (the C++ front end has checked the arguments) */
    if ((b->id == BuiltinId::Clzg || b->id == BuiltinId::Ctzg ||
         b->id == BuiltinId::Popcountg) &&
        count >= 1 && count <= 2) {
        uint32_t fallback = 0;
        if (count == 2)
            fallback =
                conversion_apply(c, args[1], type_basic(AstTypeKind::Int));
        return builtin_bit_count_lower(c, b->id, conversion_decay(c, args[0]),
                                       fallback, 0);
    }
    if (b->id == BuiltinId::CpuSupports || b->id == BuiltinId::CpuIs ||
        b->id == BuiltinId::CpuInit) {
        IdList queried;
        id_list_init(c, &queried);
        for (auto arg : common::vspan(args, count))
            id_list_append(&queried, conversion_decay(c, arg));
        return builtin_x86_cpu_build(c, b, &queried, 0);
    }
    /* the x86 vector builtins expanded into lanes, as the parsed call does:
       the arguments converted to the signature's types first */
    if (b->id == BuiltinId::X86Simd || b->id == BuiltinId::X86Instruction ||
        b->id == BuiltinId::X86Stencil || b->id == BuiltinId::X86Pcmpstr) {
        const Ctype *f = type_at(c, builtin_type(c, b));
        IdList typed;
        id_list_init(c, &typed);
        for (uint32_t i = 0; i < count; i++) {
            uint32_t a = args[i];
            if (i < f->n)
                a = conversion_apply(c, a, c->types.params[f->aux + i]);
            id_list_append(&typed, a);
        }
        if (b->id == BuiltinId::X86Instruction)
            return builtin_x86_instruction_build(c, b, &typed, t, 0);
        if (b->id == BuiltinId::X86Stencil)
            return builtin_x86_stencil_build(c, b, &typed, t, 0);
        if (b->id == BuiltinId::X86Pcmpstr)
            return builtin_x86_pcmpstr_build(c, b, &typed, t, 0);
        return builtin_x86_simd_build(c, b, &typed, t, 0);
    }
    if (b->id == BuiltinId::Isfpclass && count == 2)
        return builtin_isfpclass_build(c, b, args, 0);
    IdList list;
    id_list_init(c, &list);
    for (auto arg : common::vspan(args, count))
        id_list_append(&list, arg);
    /* (nan of a string folding does not know: the library's, as C's) */
    if ((b->id == BuiltinId::Nan || b->id == BuiltinId::Nanf ||
         b->id == BuiltinId::Nans) &&
        count == 1) {
        uint32_t n = builtin_node_new(c, b->id, t, 0, &list);
        Value cv{};
        if (eval(c, n, &cv) &&
            (cv.kind == ValueKind::Integer || cv.kind == ValueKind::Float))
            return n;
        return builtin_library_call_build(c, b, builtin_type(c, b), t, &list,
                                          0);
    }
    return builtin_node_new(c, b->id, t, 0, &list);
}

int ast_builder_x86_header_params(const char *name, size_t length)
{
    return x86_header_body_params(name, length);
}

uint32_t library_call_build(Context *c, const char *name,
                            common::VspanRange<const uint32_t> args,
                            uint32_t loc)
{
    const Builtin *b = builtin_table_get();

    /* (ast_builder_builtin leaves the library ones out) */
    while (b->name && strcmp(b->name, name))
        b++;
    if (!b->name)
        return 0;
    AstQualifiedType ft = builtin_type(c, b);
    const Ctype *f = type_at(c, ft);
    IdList typed;

    id_list_init(c, &typed);
    for (uint32_t i = 0; i < args.size(); i++)
        id_list_append(
            &typed, conversion_apply(c, args[i], c->types.params[f->aux + i]));
    uint32_t s = symbol_new(c, AstSymbolKind::Builtin, 0, ft, loc);

    c->syms[s].val = b - builtin_table_get();
    uint32_t fn = node_new(c, AstNodeKind::Variable, ft, loc);

    node_at(c, fn)->a = s;
    AstQualifiedType result = ast_type_unqualified(type_at(c, ft)->base);
    uint32_t call = node_new(c, AstNodeKind::Call, result, loc);

    node_at(c, call)->a = conversion_decay(c, fn);
    node_at(c, call)->b = id_list_freeze(c, &typed);
    node_at(c, call)->c = typed.size();
    return call;
}

uint32_t ast_builder_x86_generic(Unit *unit, const char *name,
                                 const uint32_t *values, uint32_t n)
{
    Context *c = context_of(unit);
    return lane_generic_build(c, name, values, n, 0);
}

/* the node an operand stands for: a constant itself, a value by a local of
   its type (nothing reads the value, only its type and which are constants) */
static uint32_t ast_builder_operand_node(Context *c,
                                         const AstBuilderOperand &operand)
{
    if (operand.constant)
        return ast_builder_integer(c, operand.type, operand.value);
    uint32_t s = ast_builder_symbol(c, AstSymbolKind::Variable, "", 0,
                                    operand.type, AstStorageClass::Auto, 0, 1);
    return ast_builder_node(c, AstNodeKind::Variable, operand.type, s, 0, 0, 0,
                            AstNodeFlagLvalue);
}

uint32_t ast_builder_x86_operands_call(Unit *unit, const char *name,
                                       size_t length, AstQualifiedType t,
                                       const AstBuilderOperand *operands,
                                       uint32_t count)
{
    Context *c = context_of(unit);
    std::array<uint32_t, 32> nodes = {};
    if (count > nodes.size())
        return 0;
    for (uint32_t i = 0; i < count; i++)
        nodes[i] = ast_builder_operand_node(c, operands[i]);
    return ast_builder_builtin_call(c, name, length, t, nodes.data(), count);
}

uint32_t ast_builder_x86_generic_operands(Unit *unit, const char *name,
                                          const AstBuilderOperand *operands,
                                          uint32_t count)
{
    Context *c = context_of(unit);
    std::array<uint32_t, 32> nodes = {};
    if (count > nodes.size())
        return 0;
    for (uint32_t i = 0; i < count; i++)
        nodes[i] = ast_builder_operand_node(c, operands[i]);
    return ast_builder_x86_generic(c, name, nodes.data(), count);
}

uint32_t ast_builder_integer(Unit *unit, AstQualifiedType t, int64_t value)
{
    Context *c = context_of(unit);
    /* the constant's value as C keeps it, in 128 bits: an unsigned type's
       is the 64 bits zero-extended */
    AstTypeKind k = type_kind(c, t);
    if (k == AstTypeKind::UnsignedLong || k == AstTypeKind::UnsignedLongLong ||
        k == AstTypeKind::Uint128)
        return node_integer_new(
            c, static_cast<I128>(static_cast<uint64_t>(value)), t, 0);
    return node_integer_new(c, static_cast<I128>(value), t, 0);
}

static uint32_t ast_builder_string_hash(const Cstr &s)
{
    return common::hash_bytes(s.s, static_cast<size_t>(s.n) * s.esz) ^
           (static_cast<uint32_t>(s.esz) << 24) ^ s.kind;
}

/* A literal of this content is one object per translation unit, as clang's: the same address wherever it is
   read (a constexpr pointer to "hello" copied to another constant), whether or not the linker merges strings. */
uint32_t ast_builder_string_data(Unit *unit, const void *bytes, uint32_t count,
                                 uint8_t size, uint8_t kind)
{
    Context *c = context_of(unit);
    size_t n = static_cast<size_t>(count) * size;
    char *keep = static_cast<char *>(heap_allocate(c, n));
    memcpy(keep, bytes, n);
    Cstr made = VCC_LITERAL(Cstr, keep, count, size, kind);
    auto [i, added] = c->string_index.try_emplace(
        ast_builder_string_hash(made), c->nstr, [&](uint32_t held) {
            const Cstr &o = c->strs[held];
            return o.n == made.n && o.esz == made.esz && o.kind == made.kind &&
                   !memcmp(o.s, made.s, n);
        });

    if (added)
        c->strs[c->nstr++] = made;
    return i;
}

uint32_t ast_builder_string(Unit *unit, AstQualifiedType element,
                            const void *bytes, uint32_t count, uint8_t size,
                            uint8_t kind)
{
    Context *c = context_of(unit);
    uint32_t i = ast_builder_string_data(c, bytes, count, size, kind);
    uint32_t r =
        node_new(c, AstNodeKind::String, type_array(c, element, count, 0), 0);
    c->nodes[r].a = i;
    c->nodes[r].flags = AstNodeFlagLvalue;
    return r;
}

uint32_t ast_builder_string_index(const Unit *unit, uint32_t node)
{
    return unit->nodes[node].a;
}

bool ast_builder_integer_value(Unit *unit, uint32_t node, uint64_t *value)
{
    Value v{};
    if (!eval(unit, node, &v) || v.kind != ValueKind::Integer)
        return false;
    *value = static_cast<uint64_t>(v.i);
    return true;
}

uint32_t ast_builder_label(Unit *unit, const char *name, size_t length)
{
    Context *c = context_of(unit);
    uint32_t l = c->nlabel++;

    memset(&c->labels[l], 0, sizeof(Label));
    c->labels[l].name = ast_builder_identifier(c, name, length);
    return l;
}

void ast_builder_label_address_taken(Unit *unit, uint32_t l)
{
    unit->labels[l].addr_taken = 1;
}

/* a string of c->strs for text, its index + 1 (as the C parser's asm
   strings are) */
static uint32_t ast_builder_asm_string(Context *c, AstBuilderAsmText text)
{
    char *keep = static_cast<char *>(heap_allocate(c, text.length + 1));
    uint32_t i = c->nstr++;

    memcpy(keep, text.text, text.length);
    keep[text.length] = 0;
    c->strs[i] = VCC_LITERAL(Cstr, keep, (uint32_t)text.length + 1, 1,
                             lex::LexTokenString);
    return i + 1;
}

uint32_t ast_builder_asm(Unit *unit, AstBuilderAsmText tmpl, bool is_volatile,
                         bool is_inline, bool extended,
                         const AstBuilderAsmOperand *operands, uint32_t outputs,
                         uint32_t count, const AstBuilderAsmText *clobbers,
                         uint32_t clobber_count, const uint32_t *labels,
                         uint32_t label_count)
{
    Context *c = context_of(unit);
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
        heap_allocate(c, (count + 1) * sizeof(AstAsmOperand)));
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
        heap_allocate(c, (clobber_count + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < clobber_count; i++)
        a->clob[i] = ast_builder_asm_string(c, clobbers[i]);
    a->nlabel = label_count;
    a->labels = static_cast<uint32_t *>(
        heap_allocate(c, (label_count + 1) * sizeof(uint32_t)));
    for (uint32_t i = 0; i < label_count; i++)
        a->labels[i] = labels[i];
    return statement_new(c, AstNodeKind::Asm, 0, ai, 0, 0);
}

void ast_builder_file_asm(Unit *unit, AstBuilderAsmText tmpl)
{
    unit->tlasm[unit->ntlasm++] =
        ast_builder_asm(unit, tmpl, false, false, false, {}, 0, 0, {}, 0);
}

uint32_t ast_builder_end_catch_function(Unit *unit)
{
    Context *c = context_of(unit);
    if (!c->eh_end_catch_sym)
        c->eh_end_catch_sym =
            ast_builder_runtime_function(c, "__cxa_end_catch", true);
    return c->eh_end_catch_sym;
}

bool ast_builder_exceptions_enabled(Unit *unit)
{
    return unit->o->eh != 0 || unit->o->ms_eh != 0;
}

bool ast_builder_has_byte_shuffle(Unit *unit, uint32_t s)
{
    return pp::target_is_x86_64(unit->o->target) &&
           x86_feature_has(x86_features_get(unit, s), X86_FEATURE_SSSE3);
}

bool ast_builder_has_wasm_feature(const Unit *unit, uint32_t feature)
{
    return pp::target_is_wasm(unit->o->target) &&
           (unit->o->wasm_features & feature) != 0;
}

uint32_t ast_builder_vector_bytes(Unit *unit, uint32_t s)
{
    if (!pp::target_is_x86_64(unit->o->target))
        return 16;
    X86Features features = x86_features_get(unit, s);
    if (x86_feature_has(features, X86_FEATURE_AVX512F))
        return 64;
    if (x86_feature_has(features, X86_FEATURE_AVX))
        return 32;
    return 16;
}

uint32_t ast_builder_integer_vector_bytes(Unit *unit, uint32_t s)
{
    if (!pp::target_is_x86_64(unit->o->target))
        return 16;
    X86Features features = x86_features_get(unit, s);
    if (x86_feature_has(features, X86_FEATURE_AVX512BW))
        return 64;
    if (x86_feature_has(features, X86_FEATURE_AVX2))
        return 32;
    if (x86_feature_has(features, X86_FEATURE_SSE2))
        return 16;
    return 0;
}

} // namespace cc

} // extern "C++"
