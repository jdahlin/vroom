/* vcc front end: declarations, cc_declaration_bind(), K&R parameters and the declaration list */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* the braced initializer of a VLA, already diagnosed: skipped unchecked */
static void declaration_vla_initializer_skip(Context *c)
{
    int depth = 0;

    do {
        if (token_is(c, lex::LexTokenLeftBrace))
            depth++;
        else if (token_is(c, lex::LexTokenRightBrace))
            depth--;
        else if (token_is(c, lex::LexTokenEof))
            report_fatal(c, tok(c)->loc, "expected '}'");
        next(c);
    } while (depth > 0);
}

/* ---------------- declarations ---------------- */

uint32_t attribute_new(Context *c, const Attrs *a)
{
    uint32_t i = c->nattr++;

    c->attr[i] = *a;
    return i;
}

/* The Microsoft compiler has no C99 inline definitions: an inline function that is not static is a COMDAT
   definition in every unit that uses it, which the linker keeps one of (the SDK's headers define printf and the
   like that way).  Clang's -fms-compatibility does the same in C. */
static void msvc_inline_comdat(Context *c, Sym *y,
                               const DeclarationSpecifiers *ds)
{
    if (!c->o->microsoft_abi || !ds->inline_ ||
        ds->sc == AstStorageClass::Static || ds->sc == AstStorageClass::Extern)
        return;
    y->flags |= AstSymbolFlagLinkonce | AstSymbolFlagWeak | AstSymbolFlagComdat;
}

/* clang's -Wdeprecated-declarations for a use at loc of name, a: the record */
VNOINLINE VCOLD void deprecated_use_report(Context *c, uint32_t loc,
                                           uint32_t name, const Attrs *a,
                                           uint32_t dloc)
{
    if (a->unavail)
        [[unlikely]] { /* clang: an error, also inside an unavailable function */
        if (a->deprmsg)
            report_error(c, loc, "'%.*s' is unavailable: %s",
                         identifier_length(name), identifier_string(name),
                         c->strs[a->deprmsg - 1].s);
        else
            report_error(c, loc, "'%.*s' is unavailable",
                         identifier_length(name), identifier_string(name));
        report_note(c, dloc,
                    "'%.*s' has been explicitly marked unavailable here",
                    identifier_length(name),
                    identifier_string(name)); /* (clang: the declaration) */
        return;
    }
    if (c->fn && (c->syms[c->fn].flags & AstSymbolFlagDeprecated) &&
        !c->attr[c->syms[c->fn].attrs].unavail)
        return; /* clang: not inside a deprecated function */
    bool reported =
        a->deprmsg
            ? report_warning(c, "deprecated-declarations", true, {}, loc, {},
                             {}, "'%.*s' is deprecated: %s",
                             identifier_length(name), identifier_string(name),
                             c->strs[a->deprmsg - 1].s)
            : report_warning(c, "deprecated-declarations", true, {}, loc, {},
                             {}, "'%.*s' is deprecated",
                             identifier_length(name), identifier_string(name));
    if (reported) /* (a warning left out, in a system header, takes its note with it) */
        report_note(c, a->depr,
                    "'%.*s' has been explicitly marked deprecated here",
                    identifier_length(name), identifier_string(name));
}

/* a deprecated tag: its record */
void tag_deprecate(Context *c, uint32_t ti, const Attrs *a)
{
    if (a->depr && !c->types.tags[ti].depr)
        c->types.tags[ti].depr = attribute_new(c, a);
}

void attribute_apply_symbol(Context *c, Sym *s, const Attrs *a)
{
    if (attribute_is_empty(a))
        return; /* (no record: sym_attrs() in emit.c reads attrs 0 as none) */
    if (a->interrupt) {
        const Ctype *ft = type_at(c, s->ty);
        if (!target_is_x86_64(c))
            report_error(c, s->loc,
                         "interrupt calling convention is supported only "
                         "for x86-64 Linux");
        else if (s->kind != AstSymbolKind::Function ||
                 ft->kind != AstTypeKind::Function)
            report_error(c, s->loc,
                         "'interrupt' attribute only applies to functions");
        else if (type_kind(c, ft->base) != AstTypeKind::Void)
            report_error(c, s->loc, "interrupt function must return void");
        else if ((ft->flags & AstTypeFlagNoPrototype) || ft->n < 1 ||
                 ft->n > 2 || !type_is_pointer(c, c->types.params[ft->aux]))
            report_error(c, s->loc,
                         "interrupt function requires a pointer parameter "
                         "optionally followed by an unsigned long");
        else if (ft->n == 2 &&
                 type_kind(c, c->types.params[ft->aux + 1]) !=
                     AstTypeKind::UnsignedLong &&
                 type_kind(c, c->types.params[ft->aux + 1]) !=
                     AstTypeKind::UnsignedLongLong)
            report_error(c, s->loc,
                         "interrupt function second parameter must have "
                         "unsigned long type");
    }
    if (a->tlsmodel != TlsModel::None && (s->kind != AstSymbolKind::Variable ||
                                          !(s->flags & AstSymbolFlagThread)))
        report_error(
            c, a->tlsloc,
            "'tls_model' attribute only applies to thread-local variables");
    if ((a->dll == CcDllimport) && s->sc == AstStorageClass::Static)
        [[unlikely]]
        report_error(
            c, s->loc,
            "'%.*s' must have external linkage when declared 'dllimport'",
            identifier_length(s->name), identifier_string(s->name));
    if (s->attrs)
        attribute_merge(&c->attr[s->attrs], a);
    else
        s->attrs = attribute_new(c, a);
    common::keep_max(s->align, a->aligned);
    if (a->weak)
        s->flags |= AstSymbolFlagWeak;
    if (a->depr)
        s->flags |= AstSymbolFlagDeprecated;
    if (a->wur)
        s->flags |= AstSymbolFlagWarnUnusedResult;
    if (a->noreturn)
        s->flags |= AstSymbolFlagNoreturn;
    if (a->always_inline)
        s->flags |= AstSymbolFlagAlwaysInline;
    if (a->noinline)
        s->flags |= AstSymbolFlagNoinline;
    if (a->noinstr)
        s->flags |= AstSymbolFlagNoInstrument;
    if (a->flags & CcAttributeFlagNodebug)
        s->flags |= AstSymbolFlagNodebug;
    if (a->gnu_inline)
        s->flags |= AstSymbolFlagGnuInline;
    if (a->used)
        s->flags |= AstSymbolFlagAttributeUsed;
    if (a->overloadable)
        s->flags |= AstSymbolFlagOverload;
}

/* the asm label a gives s, declared again at loc: clang takes the one the
   first declaration has, or one given before a use */
static void asm_label_check(Context *c, const Sym *s, const Attrs *a,
                            uint32_t loc)
{
    /* (enable_if makes functions that this table keeps as one symbol) */
    if (!a->asmname || a->enable_if)
        return;
    if (s->attrs && c->attr[s->attrs].asmname) {
        if (strcmp(c->strs[c->attr[s->attrs].asmname - 1].s,
                   c->strs[a->asmname - 1].s) == 0)
            return;
        report_error(c, loc, "conflicting asm label");
        report_note(c, s->loc, "previous declaration is here");
    } else if (s->flags & AstSymbolFlagUsed) {
        const char *what = "variable";
        if (s->kind == AstSymbolKind::Function)
            what = "function";
        report_error(c, loc, "cannot apply asm label to %s after its first use",
                     what);
    }
}

/* the register in `at` of a register variable of type t declared at loc,
   which a global one's must be a reserved register and hold ([impl.clang]) */
static void register_variable_check(Context *c, AstQualifiedType t, bool file,
                                    uint32_t loc, Attrs *at)
{
    if (!file) {
        at->asmname = asm_register_word(c, at->asmname);
        return;
    }
    const char *name = c->strs[at->asmname - 1].s;
    const uint32_t bits =
        frontend::assembly_global_register_bits(target_is_x86_64(c), name);
    if (!bits)
        report_error(c, loc,
                     "register '%s' unsuitable for global register "
                     "variables on this target",
                     name);
    else if (type_size(c, t) * 8 != bits)
        report_error(
            c, loc, "size of register '%s' does not match variable size", name);
    else if (!type_is_integer(c, t) && !type_is_pointer(c, t))
        report_error(c, loc, "unsupported type for named register variable");
}

/* -g: the static local s is function fn's (debug-unit.cpp lists it there); a
   record of its own, as another symbol may share s's */
static void debug_owner_note(Context *c, uint32_t s, uint32_t fn)
{
    Attrs a = {};

    if (c->syms[s].attrs)
        a = c->attr[c->syms[s].attrs];
    a.debug_owner = fn;
    c->syms[s].attrs = attribute_new(c, &a);
}

/* the file-scope entity name refers to, if any */
uint32_t symbol_file_scope_find(Context *c, uint32_t name)
{
    for (uint32_t s = symbol_lookup(c, name); s; s = c->syms[s].shadow)
        if (c->syms[s].depth == 0)
            return s;
    return 0;
}

/* the file-scope sym named s (the emitter: alias targets), or 0 */
uint32_t symbol_global_find(Unit *unit, const char *s)
{
    Context *c = context_of(unit);
    size_t n = strlen(s);
    uint32_t id = port::intern_find(s, n, port::intern_hash(s, n));

    if (id) {
        return symbol_file_scope_find(c, id);
    }
    return 0;
}

uint32_t declaration_bind(Context *c, const DeclarationSpecifiers *ds,
                          Declarator *d, AstQualifiedType t, bool file)
{
    Attrs at = d->at;
    uint32_t s = 0, prev = 0;
    bool inherit_type = true;

    attribute_merge(&at, &ds->at);
    if (type_is_function(
            c, t)) { /* the parameters' pass_object_size: overload preference */
        at.enable_if = static_cast<uint8_t>(
            std::min<uint32_t>(255, at.enable_if + c->param_prefer));
        c->param_prefer = 0;
    }
    if (!at.visibility && c->nvis && file)
        at.visibility =
            c->visstk[c->nvis - 1]; /* #pragma GCC visibility push */
    if (c->target_region && !at.x86_target && type_is_function(c, t)) {
        /* #pragma clang attribute push; the function's own attribute wins */
        at.x86_features = c->target_region_features;
        at.x86_target = 1;
    }
    common::keep_max(at.aligned, ds->align);
    if (d->at.mode && type_is_arithmetic(c, t)) {
        const AstTypeKind k =
            attribute_mode_kind(c, d->at.mode, type_is_signed(c, t));

        if (k != AstTypeKind::Void)
            t = ast_qualified_type(k, ast_type_qualifiers(t));
    }
    if (at.vecsize)
        t = declarator_vector_attribute_apply(c, t, at.vecsize, d->loc);
    if (at.fnabi != FunctionAbi::Default) [[unlikely]] {
        /* ms_abi / sysv_abi: on the function type (through pointers), the target's own as 0 */
        FunctionAbi conv =
            at.fnabi ==
                    (target_is_windows(c) ? FunctionAbi::Ms : FunctionAbi::Sysv)
                ? FunctionAbi::Default
                : at.fnabi;
        AstQualifiedType ft = function_abi_type(c, t, conv);

        if (ft)
            t = ft;
        else
            report_warning(
                c, "ignored-attributes", true, {}, at.fnabi_loc, {}, {},
                "'%s' only applies to function types; type here is '%s'",
                at.fnabi == FunctionAbi::Ms ? "ms_abi" : "sysv_abi",
                tyname(c, t));
    }
    if (at.extvec && ds->sc == AstStorageClass::Typedef && type_is_bitint(c, t))
        report_error(
            c, d->loc,
            "vector integer elements wider than 128 bits are not supported");
    else if (at.extvec && ds->sc == AstStorageClass::Typedef &&
             type_is_arithmetic(c, t) && !type_is_complex(c, t)) {
        /* clang: n elements, the size rounded up to a power of 2 (float3: 16) */
        uint64_t sz = type_kind(c, t) == AstTypeKind::Bool
                          ? (at.extvec + 7) / 8
                          : static_cast<uint64_t>(at.extvec) * type_size(c, t),
                 p = 1;

        while (p < sz)
            p <<= 1;
        {
            Ctype v = *type_at(c, type_vector(c, t, static_cast<uint32_t>(p)));

            v.ext = static_cast<uint16_t>(at.extvec);
            if (type_kind(c, t) == AstTypeKind::Bool) {
                v.n = at.extvec;
                if (target_is_x86_64(c))
                    v.align = static_cast<uint32_t>(p);
            }
            t = ast_qualified_type(
                type_intern(c, &v),
                0); /* (the element's qualifiers are not the vector's, as clang) */
        }
    }
    if (ds->sc == AstStorageClass::Typedef) {
        if (at.aligned)
            t = type_aligned(c, t, at.aligned);
        if (at.transparent && type_kind(c, t) == AstTypeKind::Union) {
            replay_tag_write(c, type_at(c, t)->aux);
            c->types.ty[ast_type_index(t)].flags |= AstTypeFlagTransparent;
        }
        prev = symbol_lookup(c, d->name);
        if (prev && c->syms[prev].depth == c->depth &&
            c->syms[prev].kind == AstSymbolKind::Typedef) {
            if (!type_is_compatible(c, c->syms[prev].ty, t) ||
                ast_type_qualifiers(c->syms[prev].ty) != ast_type_qualifiers(t))
                report_error(c, d->loc,
                             "typedef redefinition with different types");
            return prev;
        }
        s = symbol_new(c, AstSymbolKind::Typedef, d->name, t, d->loc);
        c->syms[s].sc = AstStorageClass::Typedef;
        if (ds->tdef &&
            ast_type_unqualified(t) == ast_type_unqualified(ds->ty)) {
            c->syms[s].tdef = ds->tdef;
        } else {
            c->syms[s].tdef = 0;
        }
        if (at.depr || at.unused || at.used)
            [[unlikely]] { /* only what a typedef's use needs */
            Attrs da = {};

            da.depr = at.depr, da.deprmsg = at.deprmsg;
            da.unused = at.unused, da.used = at.used;
            attribute_apply_symbol(c, &c->syms[s], &da);
        }
        symbol_bind(c, s);
        if (type_is_record(c, t) || type_kind(c, t) == AstTypeKind::Enum) {
            Tag *r = &c->types.tags[type_at(c, t)->aux];

            if (!r->name && !r->typedef_name && file) {
                replay_tag_write(c, type_at(c, t)->aux);
                r->typedef_name = d->name;
            }
        }
        if (file)
            c->toplevel[c->ntoplevel++] = s;
        return s;
    }
    const AstSymbolKind kind = type_is_function(c, t) ? AstSymbolKind::Function
                                                      : AstSymbolKind::Variable;
    if (kind == AstSymbolKind::Variable && type_is_void(c, t) &&
        ds->sc != AstStorageClass::Extern) {
        report_error(c, d->loc, "variable has incomplete type 'void'");
        d->invalid = true;
    }
    /* redeclarations: the same entity in the same scope, or a block-scope extern */
    prev = 0;
    {
        uint32_t p = symbol_lookup(c, d->name);
        bool same = p && c->syms[p].depth == c->depth;
        bool linkage = file || ds->sc == AstStorageClass::Extern ||
                       kind == AstSymbolKind::Function;

        if (same && linkage) {
            prev = p;
        } else if (same && c->syms[p].kind != AstSymbolKind::Typedef) {
            report_error(c, d->loc, "redefinition of '%.*s'",
                         identifier_length(d->name),
                         identifier_string(d->name));
            report_note(c, c->syms[p].loc, "previous definition is here");
        } else if (!file && linkage) {
            /* An extern declaration inherits the nearest visible declaration
			   with linkage, including one in an enclosing block. */
            inherit_type = p && (c->syms[p].flags & AstSymbolFlagGlobal);
            if (inherit_type) {
                prev = p;
            } else {
                prev = symbol_file_scope_find(c, d->name);
            }
        }
    }
    if (prev && kind == AstSymbolKind::Function &&
        c->syms[prev].kind == AstSymbolKind::Function &&
        (at.overloadable || (c->syms[prev].flags & AstSymbolFlagOverload))) {
        /* overloadable: redeclare the member with this type, or add one to the set */
        uint32_t head = prev, q = 0;

        for (q = head; q; q = c->syms[q].ovl)
            if (type_is_compatible(c, c->syms[q].ty, t))
                break;
        if (q) {
            prev = q;
        } else if (at.overloadable) {

            /* clang: the first declaration may be unmarked (libc's open before glibc's fortified overloads); it
               keeps its name and heads the set */
            c->syms[head].flags |= AstSymbolFlagOverload;

            s = symbol_new(c, kind, d->name, t, d->loc);
            Sym *y = &c->syms[s];
            y->sc = ds->sc;
            y->depth = c->syms[head].depth;
            y->flags |= AstSymbolFlagGlobal;
            if (ds->inline_)
                y->flags |= AstSymbolFlagInline |
                            (ds->sc != AstStorageClass::Extern
                                 ? static_cast<uint32_t>(
                                       AstSymbolFlagInlineWithoutExtern)
                                 : 0);
            msvc_inline_comdat(c, y, ds);
            if (ds->noreturn)
                y->flags |= AstSymbolFlagNoreturn;
            attribute_apply_symbol(c, y, &at);
            for (q = head; c->syms[q].ovl; q = c->syms[q].ovl)
                ;
            c->syms[q].ovl = s;
            if (file)
                c->toplevel[c->ntoplevel++] = s;
            mangle_overload_name_set(c, s);
            return s;
        } else {
            report_error(
                c, d->loc,
                at.overloadable ? "redeclaration of '%.*s' must not have the "
                                  "'overloadable' attribute"
                                : "redeclaration of '%.*s' must have the "
                                  "'overloadable' attribute",
                identifier_length(d->name), identifier_string(d->name));
            return head;
        }
    }
    if (prev && (c->syms[prev].flags & AstSymbolFlagInvalid) &&
        c->syms[prev].kind != kind) [[unlikely]]
        prev =
            0; /* a placeholder left by parser recovery (cc_recovery_restore): replaced */
    if ((prev && kind == AstSymbolKind::Function &&
         type_is_function(c, c->syms[prev].ty) && type_is_function(c, t)) &&
        type_at(c, c->syms[prev].ty)->ext != type_at(c, t)->ext) [[unlikely]] {
        /* x86-64 ms_abi / sysv_abi: a redeclaration without one keeps the earlier's (clang) */
        if (!type_at(c, t)->ext)
            t = function_abi_type(
                c, t,
                static_cast<FunctionAbi>(type_at(c, c->syms[prev].ty)->ext));
        else if (!type_at(c, c->syms[prev].ty)->ext) {
            report_error(c, d->loc,
                         "function declared '%s' here was previously "
                         "declared without calling convention",
                         func_abi(c, t) == FunctionAbi::Ms ? "ms_abi"
                                                           : "sysv_abi");
            report_note(c, c->syms[prev].loc, "previous declaration is here");
            t = function_abi_type(c, t, FunctionAbi::Default);
        }
    }
    if (prev) {
        Sym *y = &c->syms[prev];

        if (y->kind != kind) {
            report_error(
                c, d->loc, "redefinition of '%.*s' as different kind of symbol",
                identifier_length(d->name), identifier_string(d->name));
            report_note(c, y->loc, "previous definition is here");
        } else if (!type_is_compatible(c, y->ty, t)) {
            report_error(c, d->loc, "conflicting types for '%.*s'",
                         identifier_length(d->name),
                         identifier_string(d->name));
            if (kind == AstSymbolKind::Function &&
                (y->flags & AstSymbolFlagDefined) &&
                y->defloc) /* (clang: a defined function's definition) */
                report_note(c, y->defloc, "previous definition is here");
            else
                report_note(c, y->loc, "previous declaration is here");
        } else {
            AstQualifiedType merged =
                inherit_type
                    ? ast_qualified_type(
                          ast_type_index(type_composite(c, y->ty, t)),
                          ast_type_qualifiers(y->ty) | ast_type_qualifiers(t))
                    : t;
            bool inner = !file && y->depth != c->depth;
            /* A composite bound is visible in the new declaration's scope;
			   completing an inner extern must not complete its outer binding. */
            if (!inner)
                y->ty = merged;
            if (ds->sc == AstStorageClass::Static &&
                kind == AstSymbolKind::Function)
                y->sc = AstStorageClass::Static;
            if (ds->inline_)
                y->flags |= AstSymbolFlagInline |
                            (ds->sc != AstStorageClass::Extern
                                 ? static_cast<uint32_t>(
                                       AstSymbolFlagInlineWithoutExtern)
                                 : 0);
            msvc_inline_comdat(c, y, ds);
            if (kind == AstSymbolKind::Function && file &&
                (!ds->inline_ || ds->sc == AstStorageClass::Extern))
                y->flags |= AstSymbolFlagExternalDeclaration;
            asm_label_check(c, y, &at, d->loc);
            attribute_apply_symbol(c, y, &at);
            if (inner) {
                /* block-scope extern: a local type, linked to the same entity */
                s = symbol_new(c, kind, d->name, merged, d->loc);
                c->syms[s].sc = AstStorageClass::Extern;
                c->syms[s].next = prev;
                c->syms[s].flags = y->flags;
                symbol_bind(c, s);
                return s;
            }
            return prev;
        }
    }
    s = symbol_new(c, kind, d->name, t, d->loc);
    {
        Sym *y = &c->syms[s];

        y->tdef = typedef_sugar_declared(c, ds->tdef, ds->ty, t);
        y->sc =
            ds->sc == AstStorageClass::Typedef ? AstStorageClass::None : ds->sc;
        if (file || ds->sc == AstStorageClass::Extern ||
            kind == AstSymbolKind::Function)
            y->flags |= AstSymbolFlagGlobal;
        if (ds->inline_)
            y->flags |=
                AstSymbolFlagInline |
                (ds->sc != AstStorageClass::Extern
                     ? static_cast<uint32_t>(AstSymbolFlagInlineWithoutExtern)
                     : 0);
        if (kind == AstSymbolKind::Function)
            msvc_inline_comdat(c, y, ds);
        if (kind == AstSymbolKind::Function && file &&
            (!ds->inline_ || ds->sc == AstStorageClass::Extern))
            y->flags |= AstSymbolFlagExternalDeclaration;
        if (ds->noreturn)
            y->flags |= AstSymbolFlagNoreturn;
        if (ds->thread)
            y->flags |= AstSymbolFlagThread;
        attribute_apply_symbol(c, y, &at);
        if (!file && kind == AstSymbolKind::Variable &&
            ds->sc != AstStorageClass::Extern &&
            ds->sc != AstStorageClass::Static && y->sc == AstStorageClass::None)
            y->sc = AstStorageClass::Auto;
        if (!file && prev == 0 &&
            (ds->sc == AstStorageClass::Extern ||
             kind == AstSymbolKind::Function)) {
            /* first declaration of a global from block scope: also the file-scope entity */
        }
    }
    symbol_bind(c, s);
    if (file)
        c->toplevel[c->ntoplevel++] = s;
    if (kind == AstSymbolKind::Function && at.overloadable)
        mangle_overload_name_set(c, s);
    if (!c->pweak.empty()) [[unlikely]]
        pragma_weak_declared(c, s);
    return s;
}

static void declaration_kr_parameters_parse(Context *c, const Declarator *fd)
{
    std::array<uint8_t, 256> seen = {0};

    /* tags declared here belong to the function, not the file (approximation: not seen by the body) */
    scope_open(c);
    c->in_proto++;
    while (!token_is(c, lex::LexTokenLeftBrace)) {
        DeclarationSpecifiers ds{};

        if (!declaration_specifiers_parse(c, &ds, true)) {
            if (!token_is(c, lex::LexTokenIdentifier) || token_keyword(tok(c)))
                report_fatal(c, tok(c)->loc,
                             "expected ';' after top level declarator");
            declaration_specifiers_unknown_type_report(c, &ds, true);
        }
        for (;;) {
            Declarator d{};
            uint32_t first = 0, nops = 0, i = 0;

            declarator_parse(c, &d, false, &first, &nops);
            attribute_list_parse(c, &d.at);
            AstQualifiedType t = declarator_apply(c, ds.ty, first, nops);
            c->ndops = first;
            if (type_is_array(c, t))
                t = type_pointer(c, type_at(c, t)->base);
            else if (type_is_function(c, t))
                t = type_pointer(c, t);
            for (i = 0; i < fd->npsyms; i++)
                if (c->syms[c->lists[fd->psyms + i]].name == d.name)
                    break;
            if (i == fd->npsyms) {
                report_error(c, d.loc, "parameter named '%.*s' is missing",
                             identifier_length(d.name),
                             identifier_string(d.name));
            } else {
                Sym *y = &c->syms[c->lists[fd->psyms + i]];

                if (i < sizeof(seen) && seen[i]++)
                    report_error(c, d.loc, "redefinition of parameter '%.*s'",
                                 identifier_length(d.name),
                                 identifier_string(d.name));
                y->ty = t;
                y->loc = d.loc;
                if (ds.sc == AstStorageClass::Register)
                    y->sc = AstStorageClass::Register;
            }
            if (!token_accept(c, lex::LexTokenComma))
                break;
        }
        token_expect_semicolon(c, "at end of declaration");
    }
    c->in_proto--;
    scope_close(c);
    if (!c->o->implicit_int)
        for (uint32_t i = 0; i < fd->npsyms && i < sizeof(seen); i++)
            if (!seen[i]) {
                const Sym *y = &c->syms[c->lists[fd->psyms + i]];

                report_error(
                    c, y->loc,
                    "parameter '%.*s' was not declared, defaults to 'int'; ISO "
                    "C99 and later do not support implicit int",
                    identifier_length(y->name), identifier_string(y->name));
            }
}

/* a declaration; block-scope ones append AST_NODE_DECLARATION statements to out */
/* the ';' ending a declaration; clang's ParseDeclGroup when it is missing: unless a
   declaration starts here, the rest is skipped through the next ';' */
static void declaration_semicolon_expect(Context *c, bool file)
{
    if (token_accept(c, lex::LexTokenSemicolon)) [[likely]]
        return;
    if (token_expect_semicolon(c, file ? "after top level declarator"
                                       : "at end of declaration") &&
        !token_is_declaration_start(c, tok(c)))
        recovery_skip_statement(c, false);
}

void psabi_site_note(Context *c, PsabiSiteKind kind, uint32_t key, uint32_t loc)
{
    auto *r = static_cast<PsabiSite *>(heap_allocate(c, sizeof(PsabiSite)));

    r->kind = kind, r->key = key, r->loc = loc;
    r->callee = 0, r->type = 0, r->result = 0;
    r->next = c->psabi_sites;
    c->psabi_sites = r;
}

/* -Wpsabi reports a definition's result at its return type */
static void wide_return_note(Context *c, uint32_t s,
                             const DeclarationSpecifiers *ds)
{
    AstQualifiedType result = type_at(c, c->syms[s].ty)->base;

    if (!type_is_vector(c, result) || type_size(c, result) <= 16) [[likely]]
        return;
    uint32_t loc = ds->loc;

    if (ds->tdef)
        loc = ds->tdef_loc;
    psabi_site_note(c, PsabiSiteKind::Result, s, loc);
}

void declaration_parse(Context *c, IdList *out, bool file)
{
    DeclarationSpecifiers ds{};
    uint32_t dbeg = tok(c)->loc;
    bool attr_decl = token_is(c, lex::LexTokenLeftSquare) &&
                     token_peek(c, 1)->kind == lex::LexTokenLeftSquare;

    if (token_is_keyword(c, KW__Static_assert)) {
        static_assert_parse(c);
        return;
    }
    if (!declaration_specifiers_parse(c, &ds, true)) {
        if (attr_decl && token_accept(c, lex::LexTokenSemicolon))
            return;
        int k = token_peek(c, 1)->kind;

        if (file &&
            ((token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c)) &&
              (k == lex::LexTokenLeftParen || k == lex::LexTokenSemicolon ||
               k == lex::LexTokenComma || k == lex::LexTokenEqual ||
               k == lex::LexTokenLeftSquare)) ||
             token_is(c, lex::LexTokenStar))) {
            /* C89 implicit int: "f(x) { ... }", "x;" at file scope */
            memset(&ds, 0, sizeof(ds));
            ds.ty = type_basic(AstTypeKind::Int);
            ds.loc = tok(c)->loc;
            if (!c->o->implicit_int) {
                uint32_t i = 0;

                /* Context::tk holds 4 tokens: peek no further than tk[3] */
                while (
                    i < 3 &&
                    token_peek(c, static_cast<int>(i))->kind ==
                        lex::LexTokenStar) /* clang: at the name in "*p = 1;" */
                    i++;
                report_error(
                    c,
                    token_peek(c, static_cast<int>(i))->kind ==
                            lex::LexTokenIdentifier
                        ? token_peek(c, static_cast<int>(i))->loc
                        : ds.loc,
                    "type specifier missing, defaults to 'int'; ISO C99 and "
                    "later do not support implicit int [-Wimplicit-int]");
            }
        } else if (token_is(c, lex::LexTokenIdentifier) &&
                   !token_keyword(tok(c))) {
            declaration_specifiers_unknown_type_report(c, &ds, true);
        } else {
            report_fatal(c, tok(c)->loc, "expected identifier or '('");
        }
    }
    if (token_accept(c, lex::LexTokenSemicolon)) {
        if (ds.constexpr_)
            report_error(c, ds.loc,
                         "constexpr can only be used in variable declarations");
        return;
    }
    for (;;) {
        Declarator d{};
        uint32_t first = 0, nops = 0, s = 0;

        declarator_parse(c, &d, false, &first, &nops);
        AstQualifiedType t = declarator_apply(c, ds.ty, first, nops);
        if (ds.constexpr_ && !type_is_function(c, t))
            t = type_qualify(c, t, AstQualifierConst);
        if (file) {
            AstQualifiedType vm = t;

            while (type_is_array(c, vm) ||
                   type_kind(c, vm) == AstTypeKind::Pointer) {
                if (type_at(c, vm)->flags & AstTypeFlagVla) {
                    report_error(c, d.loc,
                                 "variably modified type declaration not "
                                 "allowed at file scope");
                    ds.invalid = true;
                    break;
                }
                vm = type_at(c, vm)->base;
            }
        }
        c->ndops = first;
        uint32_t label_loc = asm_label_parse(c, &d.at);
        /* (clang: a register variable's register must be one the target has) */
        if (ds.sc == AstStorageClass::Register && d.at.asmname &&
            !asm_register_name_is_known(c, c->strs[d.at.asmname - 1].s))
            report_error(c, label_loc, "unknown register name '%s' in asm",
                         c->strs[d.at.asmname - 1].s);
        else if (ds.sc == AstStorageClass::Register && d.at.asmname)
            register_variable_check(c, t, file, d.loc, &d.at);
        if ((file && (ds.sc == AstStorageClass::Auto ||
                      (ds.sc == AstStorageClass::Register && !d.at.asmname))) &&
            d.name) [[unlikely]] {
            /* (GNU: a global register variable, "register T x asm("reg")", is fine) */
            /* (clang: the declaration is invalid; a function's at the declaration's start) */
            if (type_is_function(c, t))
                report_error(c, dbeg, "illegal storage class on function");
            else
                report_error(c, d.loc,
                             "illegal storage class on file-scoped variable");
            ds.invalid = true;
        }
        attribute_list_parse(c, &d.at);
        if (ds.auto_type) {

            if (!token_is(c, lex::LexTokenEqual) && c->o->std == 23 && d.name) {
                /* clang's text for C23 'auto' (vcc cannot tell it from __auto_type here) */
                DeclarationSpecifiers d2 = ds;

                report_error(c, d.loc,
                             "declaration of variable '%.*s' with deduced "
                             "type 'auto' requires an initializer",
                             identifier_length(d.name),
                             identifier_string(d.name));
                d2.auto_type = false, d2.invalid = true,
                d2.ty = type_basic(AstTypeKind::Int);
                declaration_bind(
                    c, &d2, &d, d2.ty,
                    file); /* (invalid: its uses say nothing more) */
                if (token_accept(c, lex::LexTokenComma))
                    continue;
                declaration_semicolon_expect(c, file);
                return;
            }
            token_expect(c, lex::LexTokenEqual,
                         "'=' (__auto_type requires an initializer)");
            uint32_t v = conversion_decay(c, assignment_parse(c));
            t = ast_qualified_type(
                ast_type_index(ast_type_unqualified(node_at(c, v)->ty)),
                ast_type_qualifiers(ds.ty) |
                    (ds.constexpr_ ? AstQualifierConst : 0));
            {
                DeclarationSpecifiers d2 = ds;

                d2.ty = t;
                s = declaration_bind(c, &d2, &d, t, file);
            }
            if (ds.constexpr_) {
                c->syms[s].flags |= AstSymbolFlagConstexpr;
                if (!constexpr_type_is_valid(c, t))
                    report_error(c, d.loc,
                                 "constexpr variable cannot have type '%s'",
                                 tyname(c, t));
                constexpr_conversion_check(c, v, t);
                if (!constexpr_initializer_is_ok(c, v))
                    report_error(c, d.loc,
                                 "constexpr variable '%.*s' must be "
                                 "initialized by a constant expression",
                                 identifier_length(d.name),
                                 identifier_string(d.name));
            }
            c->syms[s].body = v;
            c->syms[s].flags |= AstSymbolFlagDefined;
            if (out) {
                uint32_t n = node_new_operands(c, AstNodeKind::Declaration,
                                               type_basic(AstTypeKind::Void),
                                               d.loc, s, v);

                node_at(c, n)->aux =
                    1; /* inferred type: its bounds are evaluated by the initializer */
                id_list_append(out, n);
            }
            if (declaration_comma_typo(c))
                return;
            if (token_accept(c, lex::LexTokenComma))
                continue;
            declaration_semicolon_expect(c, file);
            return;
        }
        if (file && d.kr && type_is_function(c, t) &&
            !token_is(c, lex::LexTokenSemicolon) &&
            !token_is(c, lex::LexTokenComma) &&
            !token_is(c, lex::LexTokenEqual))
            declaration_kr_parameters_parse(c, &d);
        else if (d.kr)
            report_error(c, d.plb,
                         "a parameter list without types is only allowed in "
                         "a function definition");
        if (type_kind(c, t) == AstTypeKind::SveBuiltin &&
            ds.sc != AstStorageClass::Typedef &&
            (file || ds.sc == AstStorageClass::Static ||
             ds.sc == AstStorageClass::Extern || ds.thread)) {
            report_error(c, d.loc, "non-local variable with sizeless type '%s'",
                         tyname(c, t));
            ds.invalid = true;
        }
        int errors = c->errors;
        s = declaration_bind(c, &ds, &d, t, file);
        if (c->o->debug && !file && c->fn && ds.sc == AstStorageClass::Static &&
            c->syms[s].kind == AstSymbolKind::Variable) [[unlikely]]
            debug_owner_note(c, s, c->fn);
        if (ds.constexpr_) {
            if (c->syms[s].kind != AstSymbolKind::Variable)
                report_error(
                    c, d.loc,
                    "constexpr can only be used in variable declarations");
            else {
                c->syms[s].flags |= AstSymbolFlagConstexpr;
                if (file)
                    c->syms[s].sc = cc::AstStorageClass::
                        Static; /* C23: file-scope constexpr has internal linkage */
                if (!constexpr_type_is_valid(c, t))
                    report_error(c, d.loc,
                                 "constexpr variable cannot have type '%s'",
                                 tyname(c, t));
            }
            if (ds.sc == AstStorageClass::Extern || ds.thread)
                report_error(c, d.loc,
                             "constexpr cannot be combined with extern or "
                             "thread-local storage");
        }
        if (ds.invalid | d.invalid) [[unlikely]] {
            c->syms[s].flags |= cc::
                AstSymbolFlagInvalid; /* its type was an error: uses say nothing more */
            report_delayed_bug(c, d.loc,
                               "an invalid declaration without an error");
        }
        if (d.has_func && c->syms[s].kind == AstSymbolKind::Function &&
            type_is_function(c, c->syms[s].ty) &&
            d.npsyms == type_at(c, c->syms[s].ty)->n) {
            c->syms[s].psyms = d.psyms + 1, c->syms[s].plb = d.plb,
            c->syms[s].ple = d.ple;
            for (uint32_t i = 0; (c->nnparam) && i < d.npsyms;
                 i++) /* a nonnull parameter: checked at calls */
                if (c->syms[c->lists[d.psyms + i]].flags & AstSymbolFlagNonnull)
                    c->syms[s].flags |= AstSymbolFlagNonnull;
        }
        if (d.at.vecsize || ds.at.vecsize || d.at.mode || ds.at.mode ||
            d.at.fnabi != FunctionAbi::Default ||
            ds.at.fnabi != FunctionAbi::Default)
            t = c->syms[s]
                    .ty; /* declare made it a vector / applied mode or ms_abi/sysv_abi: initialize that */
        if (type_is_function(c, t) && ds.sc != AstStorageClass::Static &&
            is_microsoft_alloca(c, d.name)) [[unlikely]] {
            /* (another type than an earlier declaration's is reported) */
            if (c->errors == errors && !has_type_of_alloca(c, t))
                report_error(c, d.loc, "conflicting types for '%.*s'",
                             identifier_length(d.name),
                             identifier_string(d.name));
            else if (token_is(c, lex::LexTokenLeftBrace))
                report_error(c, d.loc, "definition of builtin function '%.*s'",
                             identifier_length(d.name),
                             identifier_string(d.name));
        }
        if (type_is_function(c, t) && token_is(c, lex::LexTokenLeftBrace)) {
            if (!file)
                report_fatal(c, tok(c)->loc,
                             "function definition is not allowed here");
            if ((c->syms[s].attrs &&
                 c->attr[c->syms[s].attrs].dll == CcDllimport) &&
                !ds.inline_) [[unlikely]]
                report_error(c, d.loc,
                             "dllimport cannot be applied to non-inline "
                             "function definition");
            wide_return_note(c, s, &ds);
            if (lazy_body_eligible(c, s, &d))
                lazy_body_capture(c, s, &d);
            else
                function_definition_parse(c, s, &d);
            return;
        }
        if ((file && d.has_func) && type_is_function(c, t) &&
            !token_is(c, lex::LexTokenSemicolon) &&
            !token_is(c, lex::LexTokenComma) &&
            !token_is(c, lex::LexTokenEqual) && !token_at_asm(c) &&
            !token_is_keyword(c, KW___attribute__) &&
            !token_is_keyword(c, KW___attribute) &&
            !token_is_declaration_start(c, tok(c)))
            [[unlikely]] { /* a declaration next: the ';' is missing (cc_declaration_semicolon_expect) */
            /* clang: "int f(int x) return x; }": the '{' is missing */
            report_error(c, tok(c)->loc,
                         "expected function body after function declarator");
            recovery_skip_statement(c, true);
            return;
        }
        if (token_accept(c, lex::LexTokenEqual)) {
            Sym *y = &c->syms[s];
            /* int a[]: the size of an earlier declaration (the composite type), if it had one */
            AstQualifiedType it =
                type_is_array(c, t) &&
                        (type_at(c, t)->flags & AstTypeFlagIncomplete) &&
                        type_is_array(c, y->ty) &&
                        !(type_at(c, y->ty)->flags &
                          (AstTypeFlagIncomplete | AstTypeFlagVla))
                    ? ast_qualified_type(ast_type_index(y->ty),
                                         ast_type_qualifiers(t))
                    : t;
            bool st = file || ds.sc == AstStorageClass::Static;
            uint32_t v = 0;
            int nerr = c->errors;
            uint32_t nconv0 = c->nconv;

            if (ds.sc == AstStorageClass::Typedef || type_is_function(c, t))
                report_error(c, d.loc, "illegal initializer");
            else if (y->attrs && c->attr[y->attrs].dll == CcDllimport)
                [[unlikely]]
                report_error(c, d.loc, "definition of dllimport data");
            if (!file && ds.sc == AstStorageClass::Extern)
                report_error(c, d.loc,
                             "declaration of block scope identifier with "
                             "linkage cannot have an initializer");
            if (type_at(c, t)->flags & AstTypeFlagVla) [[unlikely]] {
                /* only = {} (C23, a GNU extension before): zero it at run time (emit gen_vla_decl) */
                if (token_is(c, lex::LexTokenLeftBrace) &&
                    token_peek(c, 1)->kind == lex::LexTokenRightBrace) {
                    next(c), next(c);
                    v = node_new(c, AstNodeKind::Zero, t, d.loc);
                } else if (token_is(c, lex::LexTokenLeftBrace)) {
                    /* clang: at the outermost size, no range */
                    report_error(
                        c, node_at(c, type_at(c, t)->n)->loc,
                        "variable-sized object may not be initialized");
                    declaration_vla_initializer_skip(c);
                    v = 0;
                } else {
                    /* clang: at the name, the initializer underlined */
                    diag::Span r = node_range(c, assignment_parse(c));

                    report(c, "error", d.loc, common::vspan(&r, 1), {},
                           "variable-sized object may not be initialized");
                    v = 0;
                }
            } else if (!file && ds.sc != AstStorageClass::Extern &&
                       ds.sc != AstStorageClass::Typedef &&
                       !type_is_function(c, t) && !type_is_array(c, t) &&
                       !type_complete(c, t)) {
                /* clang: the variable is invalid, its initializer not checked */
                report_error(c, d.loc, "variable has incomplete type '%s'",
                             tyname(c, t));
                c->syms[s].flags |= AstSymbolFlagInvalid;
                if (type_is_record(c, t) ||
                    type_kind(c, t) == AstTypeKind::Enum)
                    report_note(c, c->types.tags[type_at(c, t)->aux].loc,
                                "forward declaration of '%s'", tyname(c, t));
                if (token_is(c, lex::LexTokenLeftBrace))
                    declaration_vla_initializer_skip(c);
                else
                    (void)assignment_parse(c);
                v = 0;
            } else {
                ConversionContext sw = c->cv_what;
                uint32_t sl = c->cv_loc;

                c->cv_what = ConversionContext::Initializer, c->cv_loc = d.loc;
                c->syms[s].defloc = d.loc;
                uint16_t nr0 = c->syms[s].nref;

                uint32_t saved_constexpr = c->constexpr_init;

                if (ds.constexpr_) {
                    c->constexpr_init = s;
                } else {
                    c->constexpr_init = 0;
                }
                c->defer_rt = st || ds.constexpr_, c->ndefer = 0;
                v = initializer_parse(c, &it, st);
                c->constexpr_init = saved_constexpr;
                if (c->syms[s].nref != nr0 && !st)
                    c->uv_any |= 2; /* (a self-reference: -Wuninitialized) */
                c->defer_rt = 0;
                c->cv_what = sw, c->cv_loc = sl;
            }
            y = &c->syms[s];
            if (ast_type_index(it) != ast_type_index(t)) {
                /* array size from the initializer */
                y->ty = ast_qualified_type(ast_type_index(it),
                                           ast_type_qualifiers(y->ty));
            }
            if (type_is_record(c, it) && !type_complete(c, it)) [[unlikely]] {
                y->flags |= cc::
                    AstSymbolFlagInvalid; /* initializer said so: its uses are silent */
                report_delayed_bug(
                    c, d.loc, "an incomplete initializer without an error");
            }
            if (y->body && file) {
                report_error(c, d.loc, "redefinition of '%.*s'",
                             identifier_length(d.name),
                             identifier_string(d.name));
                report_note(c, y->loc, "previous definition is here");
            }
            y->body = v;
            y->flags |= AstSymbolFlagDefined;
            if (ds.constexpr_ && c->errors == nerr &&
                !constexpr_initializer_is_ok(c, v))
                report_error(c, d.loc,
                             "constexpr variable '%.*s' must be initialized "
                             "by a constant expression",
                             identifier_length(d.name),
                             identifier_string(d.name));
            {
                uint32_t bad = 0;

                /* not after an error in the initializer (clang: no follow-on error), but after
				   conversion errors, which are clang's warnings defaulting to errors */
                bool ok = true;

                if (st && !ds.constexpr_ && v &&
                    static_cast<uint32_t>(c->errors) - c->nconv ==
                        static_cast<uint32_t>(nerr) - nconv0) {
                    c->sie = c->errors != nerr;
                    ok = initializer_static_is_ok(c, y->ty, v, &bad);
                    c->sie = false;
                }
                if (!ok) {
                    diag::Span r = node_range(c, bad);

                    report(
                        c, "error", expression_location(c, bad),
                        common::vspan(&r, 1), {},
                        "initializer element is not a compile-time constant");
                    /* the runtime-behaviour warnings only for an initializer that runs (not a constant) */
                    for (int k = 0; k < c->ndefer; k++)
                        report_warning(
                            c, "division-by-zero", true, {}, c->defer[k].loc,
                            common::vspan(&c->defer[k].r, 1), {},
                            "%s by zero is undefined",
                            c->defer[k].rem ? "remainder" : "division");
                }
                c->ndefer = 0;
            }
            y = &c->syms[s];
            if (out && !st) {
                uint32_t n = node_new_operands(c, AstNodeKind::Declaration,
                                               type_basic(AstTypeKind::Void),
                                               d.loc, s, v);

                id_list_append(out, n);
            }
        } else {
            Sym *y = &c->syms[s];

            if (ds.constexpr_ && y->kind == AstSymbolKind::Variable)
                report_error(c, d.loc,
                             "constexpr variable '%.*s' must be initialized "
                             "by a constant expression",
                             identifier_length(d.name),
                             identifier_string(d.name));
            if (y->kind == AstSymbolKind::Variable &&
                ds.sc != AstStorageClass::Extern &&
                ds.sc != AstStorageClass::Typedef) {
                if (file && (y->attrs && c->attr[y->attrs].dll == CcDllimport &&
                             !(y->flags & AstSymbolFlagDefined))) [[unlikely]] {
                    if (y->sc == AstStorageClass::None) {
                        y->sc = AstStorageClass::Extern;
                    }
                } /* Windows: dllimport int x; declares, as extern */
                else if (file)
                    y->flags |= AstSymbolFlagTentative;
                else if (!type_complete(c, y->ty) &&
                         ds.sc != AstStorageClass::Static) {
                    if (type_is_array(c, y->ty))
                        report_error(
                            c, d.loc,
                            "definition of variable with array type needs an "
                            "explicit size or an initializer");
                    else if (!type_is_void(c,
                                           y->ty)) { /* void: declare said so */
                        report_error(c, d.loc,
                                     "variable has incomplete type '%s'",
                                     tyname(c, y->ty));
                        report_forward_note(c, y->ty);
                    }
                    y->flags |= AstSymbolFlagInvalid;
                }
                if (out && (y->sc == AstStorageClass::Auto ||
                            y->sc == AstStorageClass::Register)) {
                    uint32_t n = node_new_operands(
                        c, AstNodeKind::Declaration,
                        type_basic(AstTypeKind::Void), d.loc, s, 0);

                    id_list_append(out, n);
                    if (uninitialized_is_tracked(c, y->ty)) {
                        c->uv_any |= 1;
                        y->flags |= AstSymbolFlagUninitializedPending;
                        if (c->nuv < 64)
                            c->uvc[c->nuv] = c->cnd, c->uv[c->nuv++] = s;
                    }
                }
            }
        }
        if (out && ds.sc == AstStorageClass::Typedef) {
            for (AstQualifiedType vm = t;
                 type_is_array(c, vm) || type_is_pointer(c, vm);
                 vm = type_at(c, vm)->base)
                if (type_at(c, vm)->flags & AstTypeFlagVla) {
                    id_list_append(
                        out, node_new_operands(c, AstNodeKind::Declaration,
                                               type_basic(AstTypeKind::Void),
                                               d.loc, s, 0));
                    break;
                }
        }
        if (c->syms[s].kind ==
            AstSymbolKind::Variable) /* the declaration's range, for notes */
            c->syms[s].plb = dbeg, c->syms[s].ple = c->previous.loc;
        if (declaration_comma_typo(c))
            return;
        if (token_accept(c, lex::LexTokenComma))
            continue;
        declaration_semicolon_expect(c, file);
        return;
    }
}

} // namespace cc

} // extern "C++"
