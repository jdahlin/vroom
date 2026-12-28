/* vcc front end: declarations, cc_declaration_bind(), K&R parameters and the declaration list */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "common/attributes.h"
#include "cc-internal.h"
#include "frontend/assembly-constraint.h"
#include "frontend/c/ast-builder.h"

namespace cc
{

/* the braced initializer of a VLA, already diagnosed: skipped unchecked */
static void declaration_vla_initializer_skip(cc::Context *c)
{
    int depth = 0;

    do {
        if (cc::token_is(c, lex::LexTokenLeftBrace))
            depth++;
        else if (cc::token_is(c, lex::LexTokenRightBrace))
            depth--;
        else if (cc::token_is(c, lex::LexTokenEof))
            cc::report_fatal(c, cc::tok(c)->loc, "expected '}'");
        cc::next(c);
    } while (depth > 0);
}

/* ---------------- declarations ---------------- */

CC_PRIVATE uint32_t attribute_new(cc::Context *c, const Attrs *a)
{
    uint32_t i = c->nattr++;

    c->attr[i] = *a;
    return i;
}

/* The Microsoft compiler has no C99 inline definitions: an inline function that is not static is a COMDAT
   definition in every unit that uses it, which the linker keeps one of (the SDK's headers define printf and the
   like that way).  Clang's -fms-compatibility does the same in C. */
static void msvc_inline_comdat(cc::Context *c, cc::Sym *y,
                               const cc::DeclarationSpecifiers *ds)
{
    if (!c->o->microsoft_abi || !ds->inline_ ||
        ds->sc == cc::AstStorageStatic || ds->sc == cc::AstStorageExtern)
        return;
    y->flags |= cc::AstSymbolFlagLinkonce | cc::AstSymbolFlagWeak |
                cc::AstSymbolFlagComdat;
}

/* clang's -Wdeprecated-declarations for a use at loc of name, a: the record */
CC_PRIVATE VNOINLINE VCOLD void
deprecated_use_report(cc::Context *c, uint32_t loc, uint32_t name,
                      const Attrs *a, uint32_t dloc)
{
    if (a->unavail)
        [[unlikely]] { /* clang: an error, also inside an unavailable function */
        if (a->deprmsg)
            cc::report_error(c, loc, "'%.*s' is unavailable: %s",
                             cc::identifier_length(name),
                             cc::identifier_string(name),
                             c->strs[a->deprmsg - 1].s);
        else
            cc::report_error(c, loc, "'%.*s' is unavailable",
                             cc::identifier_length(name),
                             cc::identifier_string(name));
        cc::report_note(
            c, dloc, "'%.*s' has been explicitly marked unavailable here",
            cc::identifier_length(name),
            cc::identifier_string(name)); /* (clang: the declaration) */
        return;
    }
    if (c->fn && (c->syms[c->fn].flags & cc::AstSymbolFlagDeprecated) &&
        !c->attr[c->syms[c->fn].attrs].unavail)
        return; /* clang: not inside a deprecated function */
    bool reported = false;
    if (a->deprmsg)
        reported = cc::report_warning(
            c, "deprecated-declarations", true, nullptr, loc, nullptr, 0,
            nullptr, 0, "'%.*s' is deprecated: %s", cc::identifier_length(name),
            cc::identifier_string(name), c->strs[a->deprmsg - 1].s);
    else
        reported = cc::report_warning(
            c, "deprecated-declarations", true, nullptr, loc, nullptr, 0,
            nullptr, 0, "'%.*s' is deprecated", cc::identifier_length(name),
            cc::identifier_string(name));
    if (reported) /* (a warning left out, in a system header, takes its note with it) */
        cc::report_note(
            c, a->depr, "'%.*s' has been explicitly marked deprecated here",
            cc::identifier_length(name), cc::identifier_string(name));
}

/* a deprecated tag: its record */
CC_PRIVATE void tag_deprecate(cc::Context *c, uint32_t ti, const Attrs *a)
{
    if (a->depr && !c->types.tags[ti].depr)
        c->types.tags[ti].depr = cc::attribute_new(c, a);
}

CC_PRIVATE void attribute_apply_symbol(cc::Context *c, cc::Sym *s,
                                       const Attrs *a)
{
    if (cc::attribute_is_empty(a))
        return; /* (no record: sym_attrs() in emit.c reads attrs 0 as none) */
    if (a->interrupt) {
        const cc::Ctype *ft = cc::type_at(c, s->ty);
        if (!cc::target_is_x86_64(c))
            cc::report_error(c, s->loc,
                             "interrupt calling convention is supported only "
                             "for x86-64 Linux");
        else if (s->kind != cc::AstSymbolFunction ||
                 ft->kind != cc::AstTypeFunction)
            cc::report_error(c, s->loc,
                             "'interrupt' attribute only applies to functions");
        else if (cc::type_kind(c, ft->base) != cc::AstTypeVoid)
            cc::report_error(c, s->loc, "interrupt function must return void");
        else if ((ft->flags & cc::AstTypeFlagNoPrototype) || ft->n < 1 ||
                 ft->n > 2 || !cc::type_is_pointer(c, c->types.params[ft->aux]))
            cc::report_error(c, s->loc,
                             "interrupt function requires a pointer parameter "
                             "optionally followed by an unsigned long");
        else if (ft->n == 2 &&
                 cc::type_kind(c, c->types.params[ft->aux + 1]) !=
                     cc::AstTypeUnsignedLong &&
                 cc::type_kind(c, c->types.params[ft->aux + 1]) !=
                     cc::AstTypeUnsignedLongLong)
            cc::report_error(c, s->loc,
                             "interrupt function second parameter must have "
                             "unsigned long type");
    }
    if (a->tlsmodel && (s->kind != cc::AstSymbolVariable ||
                        !(s->flags & cc::AstSymbolFlagThread)))
        cc::report_error(
            c, a->tlsloc,
            "'tls_model' attribute only applies to thread-local variables");
    if ((a->dll == cc::CcDllimport) && s->sc == cc::AstStorageStatic)
        [[unlikely]]
        cc::report_error(
            c, s->loc,
            "'%.*s' must have external linkage when declared 'dllimport'",
            cc::identifier_length(s->name), cc::identifier_string(s->name));
    if (s->attrs)
        cc::attribute_merge(&c->attr[s->attrs], a);
    else
        s->attrs = cc::attribute_new(c, a);
    common::keep_max(s->align, a->aligned);
    if (a->weak)
        s->flags |= cc::AstSymbolFlagWeak;
    if (a->depr)
        s->flags |= cc::AstSymbolFlagDeprecated;
    if (a->wur)
        s->flags |= cc::AstSymbolFlagWarnUnusedResult;
    if (a->noreturn)
        s->flags |= cc::AstSymbolFlagNoreturn;
    if (a->always_inline)
        s->flags |= cc::AstSymbolFlagAlwaysInline;
    if (a->noinline)
        s->flags |= cc::AstSymbolFlagNoinline;
    if (a->noinstr)
        s->flags |= cc::AstSymbolFlagNoInstrument;
    if (a->flags & CcAttributeFlagNodebug)
        s->flags |= cc::AstSymbolFlagNodebug;
    if (a->gnu_inline)
        s->flags |= cc::AstSymbolFlagGnuInline;
    if (a->used)
        s->flags |= cc::AstSymbolFlagAttributeUsed;
    if (a->overloadable)
        s->flags |= cc::AstSymbolFlagOverload;
}

/* the asm label a gives s, declared again at loc: clang takes the one the
   first declaration has, or one given before a use */
static void asm_label_check(cc::Context *c, const cc::Sym *s, const Attrs *a,
                            uint32_t loc)
{
    /* (enable_if makes functions that this table keeps as one symbol) */
    if (!a->asmname || a->enable_if)
        return;
    if (s->attrs && c->attr[s->attrs].asmname) {
        if (strcmp(c->strs[c->attr[s->attrs].asmname - 1].s,
                   c->strs[a->asmname - 1].s) == 0)
            return;
        cc::report_error(c, loc, "conflicting asm label");
        cc::report_note(c, s->loc, "previous declaration is here");
    } else if (s->flags & cc::AstSymbolFlagUsed) {
        const char *what = "variable";
        if (s->kind == cc::AstSymbolFunction)
            what = "function";
        cc::report_error(
            c, loc, "cannot apply asm label to %s after its first use", what);
    }
}

/* the register in `at` of a register variable of type t declared at loc,
   which a global one's must be a reserved register and hold ([impl.clang]) */
static void register_variable_check(cc::Context *c, cc::AstQualifiedType t,
                                    bool file, uint32_t loc, Attrs *at)
{
    if (!file) {
        at->asmname = cc::asm_register_word(c, at->asmname);
        return;
    }
    const char *name = c->strs[at->asmname - 1].s;
    const uint32_t bits =
        frontend::assembly_global_register_bits(cc::target_is_x86_64(c), name);
    if (!bits)
        cc::report_error(c, loc,
                         "register '%s' unsuitable for global register "
                         "variables on this target",
                         name);
    else if (cc::type_size(c, t) * 8 != bits)
        cc::report_error(
            c, loc, "size of register '%s' does not match variable size", name);
    else if (!cc::type_is_integer(c, t) && !cc::type_is_pointer(c, t))
        cc::report_error(c, loc,
                         "unsupported type for named register variable");
}

/* -g: the static local s is function fn's (debug-unit.cpp lists it there); a
   record of its own, as another symbol may share s's */
static void debug_owner_note(cc::Context *c, uint32_t s, uint32_t fn)
{
    Attrs a = {};

    if (c->syms[s].attrs)
        a = c->attr[c->syms[s].attrs];
    a.debug_owner = fn;
    c->syms[s].attrs = cc::attribute_new(c, &a);
}

/* the file-scope entity name refers to, if any */
CC_PRIVATE uint32_t symbol_file_scope_find(cc::Context *c, uint32_t name)
{
    for (uint32_t s = cc::symbol_lookup(c, name); s; s = c->syms[s].shadow)
        if (c->syms[s].depth == 0)
            return s;
    return 0;
}

/* the file-scope sym named s (the emitter: alias targets), or 0 */
uint32_t symbol_global_find(cc::Unit *unit, const char *s)
{
    cc::Context *c = cc::context_of(unit);
    size_t n = strlen(s);
    uint32_t id = port::intern_find(s, n, port::intern_hash(s, n));

    if (id) {
        return cc::symbol_file_scope_find(c, id);
    }
    return 0;
}

CC_PRIVATE uint32_t declaration_bind(cc::Context *c,
                                     const cc::DeclarationSpecifiers *ds,
                                     cc::Declarator *d, cc::AstQualifiedType t,
                                     bool file)
{
    Attrs at = d->at;
    uint32_t s = 0, prev = 0;
    int kind = 0;
    bool inherit_type = true;

    cc::attribute_merge(&at, &ds->at);
    if (cc::type_is_function(
            c, t)) { /* the parameters' pass_object_size: overload preference */
        at.enable_if = static_cast<uint8_t>(
            std::min<uint32_t>(255, at.enable_if + c->param_prefer));
        c->param_prefer = 0;
    }
    if (!at.visibility && c->nvis && file)
        at.visibility =
            c->visstk[c->nvis - 1]; /* #pragma GCC visibility push */
    if (c->target_region && !at.x86_target && cc::type_is_function(c, t)) {
        /* #pragma clang attribute push; the function's own attribute wins */
        at.x86_features = c->target_region_features;
        at.x86_target = 1;
    }
    common::keep_max(at.aligned, ds->align);
    if (d->at.mode && cc::type_is_arithmetic(c, t)) {
        int k =
            cc::attribute_mode_kind(c, d->at.mode, cc::type_is_signed(c, t));

        if (k)
            t = cc::ast_qualified_type(k, cc::ast_type_qualifiers(t));
    }
    if (at.vecsize)
        t = cc::declarator_vector_attribute_apply(c, t, at.vecsize, d->loc);
    if (at.fnabi) [[unlikely]] {
        /* ms_abi / sysv_abi: on the function type (through pointers), the target's own as 0 */
        int conv = 0;
        if (at.fnabi ==
            (cc::target_is_win64(c) ? cc::CcFnabiMs : cc::CcFnabiSysv)) {
            conv = cc::CcFnabiDefault;
        } else {
            conv = static_cast<int>(at.fnabi);
        }
        cc::AstQualifiedType ft = cc::ty_fnabi(c, t, conv);

        if (ft)
            t = ft;
        else
            cc::report_warning(
                c, "ignored-attributes", true, nullptr, at.fnabi_loc, nullptr,
                0, nullptr, 0,
                "'%s' only applies to function types; type here is '%s'",
                at.fnabi == cc::CcFnabiMs ? "ms_abi" : "sysv_abi",
                cc::tyname(c, t));
    }
    if (at.extvec && ds->sc == cc::AstStorageTypedef &&
        cc::type_is_bitint(c, t))
        cc::report_error(
            c, d->loc,
            "vector integer elements wider than 128 bits are not supported");
    else if (at.extvec && ds->sc == cc::AstStorageTypedef &&
             cc::type_is_arithmetic(c, t) && !cc::type_is_complex(c, t)) {
        /* clang: n elements, the size rounded up to a power of 2 (float3: 16) */
        uint64_t sz = cc::type_kind(c, t) == cc::AstTypeBool
                          ? (at.extvec + 7) / 8
                          : static_cast<uint64_t>(at.extvec) *
                                cc::type_size(c, t),
                 p = 1;

        while (p < sz)
            p <<= 1;
        {
            cc::Ctype v = *cc::type_at(
                c, cc::type_vector(c, t, static_cast<uint32_t>(p)));

            v.ext = static_cast<uint16_t>(at.extvec);
            if (cc::type_kind(c, t) == cc::AstTypeBool) {
                v.n = at.extvec;
                if (cc::target_is_x86_64(c))
                    v.align = static_cast<uint32_t>(p);
            }
            t = cc::ast_qualified_type(
                cc::type_intern(c, &v),
                0); /* (the element's qualifiers are not the vector's, as clang) */
        }
    }
    if (ds->sc == cc::AstStorageTypedef) {
        if (at.aligned)
            t = cc::type_aligned(c, t, at.aligned);
        if (at.transparent && cc::type_kind(c, t) == cc::AstTypeUnion) {
            cc::replay_tag_write(c, cc::type_at(c, t)->aux);
            c->types.ty[cc::ast_type_index(t)].flags |=
                cc::AstTypeFlagTransparent;
        }
        prev = cc::symbol_lookup(c, d->name);
        if (prev && c->syms[prev].depth == c->depth &&
            c->syms[prev].kind == cc::AstSymbolTypedef) {
            if (!cc::type_is_compatible(c, c->syms[prev].ty, t) ||
                cc::ast_type_qualifiers(c->syms[prev].ty) !=
                    cc::ast_type_qualifiers(t))
                cc::report_error(c, d->loc,
                                 "typedef redefinition with different types");
            return prev;
        }
        s = cc::symbol_new(c, cc::AstSymbolTypedef, d->name, t, d->loc);
        c->syms[s].sc = cc::AstStorageTypedef;
        if (ds->tdef &&
            cc::ast_type_unqualified(t) == cc::ast_type_unqualified(ds->ty)) {
            c->syms[s].tdef = ds->tdef;
        } else {
            c->syms[s].tdef = 0;
        }
        if (at.depr || at.unused || at.used)
            [[unlikely]] { /* only what a typedef's use needs */
            Attrs da = {};

            da.depr = at.depr, da.deprmsg = at.deprmsg;
            da.unused = at.unused, da.used = at.used;
            cc::attribute_apply_symbol(c, &c->syms[s], &da);
        }
        cc::symbol_bind(c, s);
        if (cc::type_is_record(c, t) ||
            cc::type_kind(c, t) == cc::AstTypeEnum) {
            cc::Tag *r = &c->types.tags[cc::type_at(c, t)->aux];

            if (!r->name && !r->typedef_name && file) {
                cc::replay_tag_write(c, cc::type_at(c, t)->aux);
                r->typedef_name = d->name;
            }
        }
        if (file)
            c->toplevel[c->ntoplevel++] = s;
        return s;
    }
    if (cc::type_is_function(c, t)) {
        kind = cc::AstSymbolFunction;
    } else {
        kind = cc::AstSymbolVariable;
    }
    if (kind == cc::AstSymbolVariable && cc::type_is_void(c, t) &&
        ds->sc != cc::AstStorageExtern) {
        cc::report_error(c, d->loc, "variable has incomplete type 'void'");
        d->invalid = true;
    }
    /* redeclarations: the same entity in the same scope, or a block-scope extern */
    prev = 0;
    {
        uint32_t p = cc::symbol_lookup(c, d->name);
        bool same = p && c->syms[p].depth == c->depth;
        bool linkage = file || ds->sc == cc::AstStorageExtern ||
                       kind == cc::AstSymbolFunction;

        if (same && linkage) {
            prev = p;
        } else if (same && c->syms[p].kind != cc::AstSymbolTypedef) {
            cc::report_error(c, d->loc, "redefinition of '%.*s'",
                             cc::identifier_length(d->name),
                             cc::identifier_string(d->name));
            cc::report_note(c, c->syms[p].loc, "previous definition is here");
        } else if (!file && linkage) {
            /* An extern declaration inherits the nearest visible declaration
			   with linkage, including one in an enclosing block. */
            inherit_type = p && (c->syms[p].flags & cc::AstSymbolFlagGlobal);
            if (inherit_type) {
                prev = p;
            } else {
                prev = cc::symbol_file_scope_find(c, d->name);
            }
        }
    }
    if (prev && kind == cc::AstSymbolFunction &&
        c->syms[prev].kind == cc::AstSymbolFunction &&
        (at.overloadable ||
         (c->syms[prev].flags & cc::AstSymbolFlagOverload))) {
        /* overloadable: redeclare the member with this type, or add one to the set */
        uint32_t head = prev, q = 0;

        for (q = head; q; q = c->syms[q].ovl)
            if (cc::type_is_compatible(c, c->syms[q].ty, t))
                break;
        if (q) {
            prev = q;
        } else if (at.overloadable) {
            cc::Sym *y = nullptr;

            /* clang: the first declaration may be unmarked (libc's open before glibc's fortified overloads); it
               keeps its name and heads the set */
            c->syms[head].flags |= cc::AstSymbolFlagOverload;

            s = cc::symbol_new(c, kind, d->name, t, d->loc);
            y = &c->syms[s];
            y->sc = static_cast<uint8_t>(ds->sc);
            y->depth = c->syms[head].depth;
            y->flags |= cc::AstSymbolFlagGlobal;
            if (ds->inline_)
                y->flags |= cc::AstSymbolFlagInline |
                            (ds->sc != cc::AstStorageExtern
                                 ? static_cast<uint32_t>(
                                       cc::AstSymbolFlagInlineWithoutExtern)
                                 : 0);
            msvc_inline_comdat(c, y, ds);
            if (ds->noreturn)
                y->flags |= cc::AstSymbolFlagNoreturn;
            cc::attribute_apply_symbol(c, y, &at);
            for (q = head; c->syms[q].ovl; q = c->syms[q].ovl)
                ;
            c->syms[q].ovl = s;
            if (file)
                c->toplevel[c->ntoplevel++] = s;
            cc::mangle_overload_name_set(c, s);
            return s;
        } else {
            cc::report_error(
                c, d->loc,
                at.overloadable ? "redeclaration of '%.*s' must not have the "
                                  "'overloadable' attribute"
                                : "redeclaration of '%.*s' must have the "
                                  "'overloadable' attribute",
                cc::identifier_length(d->name), cc::identifier_string(d->name));
            return head;
        }
    }
    if (prev && (c->syms[prev].flags & cc::AstSymbolFlagInvalid) &&
        c->syms[prev].kind != kind) [[unlikely]]
        prev =
            0; /* a placeholder left by parser recovery (cc_recovery_restore): replaced */
    if ((prev && kind == cc::AstSymbolFunction &&
         cc::type_is_function(c, c->syms[prev].ty) &&
         cc::type_is_function(c, t)) &&
        cc::type_at(c, c->syms[prev].ty)->ext != cc::type_at(c, t)->ext)
        [[unlikely]] {
        /* x86-64 ms_abi / sysv_abi: a redeclaration without one keeps the earlier's (clang) */
        if (!cc::type_at(c, t)->ext)
            t = cc::ty_fnabi(c, t, cc::type_at(c, c->syms[prev].ty)->ext);
        else if (!cc::type_at(c, c->syms[prev].ty)->ext) {
            cc::report_error(c, d->loc,
                             "function declared '%s' here was previously "
                             "declared without calling convention",
                             cc::type_at(c, t)->ext == cc::CcFnabiMs
                                 ? "ms_abi"
                                 : "sysv_abi");
            cc::report_note(c, c->syms[prev].loc,
                            "previous declaration is here");
            t = cc::ty_fnabi(c, t, 0);
        }
    }
    if (prev) {
        cc::Sym *y = &c->syms[prev];

        if (y->kind != kind) {
            cc::report_error(
                c, d->loc, "redefinition of '%.*s' as different kind of symbol",
                cc::identifier_length(d->name), cc::identifier_string(d->name));
            cc::report_note(c, y->loc, "previous definition is here");
        } else if (!cc::type_is_compatible(c, y->ty, t)) {
            cc::report_error(c, d->loc, "conflicting types for '%.*s'",
                             cc::identifier_length(d->name),
                             cc::identifier_string(d->name));
            if (kind == cc::AstSymbolFunction &&
                (y->flags & cc::AstSymbolFlagDefined) &&
                y->defloc) /* (clang: a defined function's definition) */
                cc::report_note(c, y->defloc, "previous definition is here");
            else
                cc::report_note(c, y->loc, "previous declaration is here");
        } else {
            cc::AstQualifiedType merged = 0;
            if (inherit_type) {
                merged = cc::ast_qualified_type(
                    cc::ast_type_index(cc::type_composite(c, y->ty, t)),
                    cc::ast_type_qualifiers(y->ty) |
                        cc::ast_type_qualifiers(t));
            } else {
                merged = t;
            }
            bool inner = !file && y->depth != c->depth;
            /* A composite bound is visible in the new declaration's scope;
			   completing an inner extern must not complete its outer binding. */
            if (!inner)
                y->ty = merged;
            if (ds->sc == cc::AstStorageStatic && kind == cc::AstSymbolFunction)
                y->sc = cc::AstStorageStatic;
            if (ds->inline_)
                y->flags |= cc::AstSymbolFlagInline |
                            (ds->sc != cc::AstStorageExtern
                                 ? static_cast<uint32_t>(
                                       cc::AstSymbolFlagInlineWithoutExtern)
                                 : 0);
            msvc_inline_comdat(c, y, ds);
            if (kind == cc::AstSymbolFunction && file &&
                (!ds->inline_ || ds->sc == cc::AstStorageExtern))
                y->flags |= cc::AstSymbolFlagExternalDeclaration;
            cc::asm_label_check(c, y, &at, d->loc);
            cc::attribute_apply_symbol(c, y, &at);
            if (inner) {
                /* block-scope extern: a local type, linked to the same entity */
                s = cc::symbol_new(c, kind, d->name, merged, d->loc);
                c->syms[s].sc = cc::AstStorageExtern;
                c->syms[s].next = prev;
                c->syms[s].flags = y->flags;
                cc::symbol_bind(c, s);
                return s;
            }
            return prev;
        }
    }
    s = cc::symbol_new(c, kind, d->name, t, d->loc);
    {
        cc::Sym *y = &c->syms[s];

        y->tdef = cc::typedef_sugar_declared(c, ds->tdef, ds->ty, t);
        uint8_t selected = 0;
        if (ds->sc == cc::AstStorageTypedef) {
            selected = cc::AstStorageNone;
        } else {
            selected = static_cast<uint8_t>(ds->sc);
        }
        y->sc = selected;
        if (file || ds->sc == cc::AstStorageExtern ||
            kind == cc::AstSymbolFunction)
            y->flags |= cc::AstSymbolFlagGlobal;
        if (ds->inline_)
            y->flags |= cc::AstSymbolFlagInline |
                        (ds->sc != cc::AstStorageExtern
                             ? static_cast<uint32_t>(
                                   cc::AstSymbolFlagInlineWithoutExtern)
                             : 0);
        if (kind == cc::AstSymbolFunction)
            msvc_inline_comdat(c, y, ds);
        if (kind == cc::AstSymbolFunction && file &&
            (!ds->inline_ || ds->sc == cc::AstStorageExtern))
            y->flags |= cc::AstSymbolFlagExternalDeclaration;
        if (ds->noreturn)
            y->flags |= cc::AstSymbolFlagNoreturn;
        if (ds->thread)
            y->flags |= cc::AstSymbolFlagThread;
        cc::attribute_apply_symbol(c, y, &at);
        if (!file && kind == cc::AstSymbolVariable &&
            ds->sc != cc::AstStorageExtern && ds->sc != cc::AstStorageStatic &&
            !y->sc)
            y->sc = cc::AstStorageAuto;
        if (!file && prev == 0 &&
            (ds->sc == cc::AstStorageExtern || kind == cc::AstSymbolFunction)) {
            /* first declaration of a global from block scope: also the file-scope entity */
        }
    }
    cc::symbol_bind(c, s);
    if (file)
        c->toplevel[c->ntoplevel++] = s;
    if (kind == cc::AstSymbolFunction && at.overloadable)
        cc::mangle_overload_name_set(c, s);
    if (!c->pweak.empty()) [[unlikely]]
        cc::pragma_weak_declared(c, s);
    return s;
}

static void declaration_kr_parameters_parse(cc::Context *c,
                                            const cc::Declarator *fd)
{
    std::array<uint8_t, 256> seen = {0};

    /* tags declared here belong to the function, not the file (approximation: not seen by the body) */
    cc::scope_open(c);
    c->in_proto++;
    while (!cc::token_is(c, lex::LexTokenLeftBrace)) {
        cc::DeclarationSpecifiers ds{};

        if (!cc::declaration_specifiers_parse(c, &ds, true)) {
            if (!cc::token_is(c, lex::LexTokenIdentifier) ||
                cc::token_keyword(cc::tok(c)))
                cc::report_fatal(c, cc::tok(c)->loc,
                                 "expected ';' after top level declarator");
            cc::declaration_specifiers_unknown_type_report(c, &ds, true);
        }
        for (;;) {
            cc::Declarator d{};
            uint32_t first = 0, nops = 0, i = 0;
            cc::AstQualifiedType t = 0;

            cc::declarator_parse(c, &d, false, &first, &nops);
            cc::attribute_list_parse(c, &d.at);
            t = cc::declarator_apply(c, ds.ty, first, nops);
            c->ndops = first;
            if (cc::type_is_array(c, t))
                t = cc::type_pointer(c, cc::type_at(c, t)->base);
            else if (cc::type_is_function(c, t))
                t = cc::type_pointer(c, t);
            for (i = 0; i < fd->npsyms; i++)
                if (c->syms[c->lists[fd->psyms + i]].name == d.name)
                    break;
            if (i == fd->npsyms) {
                cc::report_error(c, d.loc, "parameter named '%.*s' is missing",
                                 cc::identifier_length(d.name),
                                 cc::identifier_string(d.name));
            } else {
                cc::Sym *y = &c->syms[c->lists[fd->psyms + i]];

                if (i < sizeof(seen) && seen[i]++)
                    cc::report_error(c, d.loc,
                                     "redefinition of parameter '%.*s'",
                                     cc::identifier_length(d.name),
                                     cc::identifier_string(d.name));
                y->ty = t;
                y->loc = d.loc;
                if (ds.sc == cc::AstStorageRegister)
                    y->sc = cc::AstStorageRegister;
            }
            if (!cc::token_accept(c, lex::LexTokenComma))
                break;
        }
        cc::token_expect_semicolon(c, "at end of declaration");
    }
    c->in_proto--;
    cc::scope_close(c);
    if (!c->o->implicit_int)
        for (uint32_t i = 0; i < fd->npsyms && i < sizeof(seen); i++)
            if (!seen[i]) {
                const cc::Sym *y = &c->syms[c->lists[fd->psyms + i]];

                cc::report_error(
                    c, y->loc,
                    "parameter '%.*s' was not declared, defaults to 'int'; ISO "
                    "C99 and later do not support implicit int",
                    cc::identifier_length(y->name),
                    cc::identifier_string(y->name));
            }
}

/* a declaration; block-scope ones append AST_NODE_DECLARATION statements to out */
/* the ';' ending a declaration; clang's ParseDeclGroup when it is missing: unless a
   declaration starts here, the rest is skipped through the next ';' */
static void declaration_semicolon_expect(cc::Context *c, bool file)
{
    if (cc::token_accept(c, lex::LexTokenSemicolon)) [[likely]]
        return;
    if (cc::token_expect_semicolon(c, file ? "after top level declarator"
                                           : "at end of declaration") &&
        !cc::token_is_declaration_start(c, cc::tok(c)))
        cc::recovery_skip_statement(c, false);
}

CC_PRIVATE void psabi_site_note(cc::Context *c, int kind, uint32_t key,
                                uint32_t loc)
{
    auto *r = static_cast<cc::PsabiSite *>(
        cc::heap_allocate(c, sizeof(cc::PsabiSite)));

    r->kind = static_cast<uint32_t>(kind), r->key = key, r->loc = loc;
    r->callee = 0, r->type = 0, r->result = 0;
    r->next = c->psabi_sites;
    c->psabi_sites = r;
}

/* -Wpsabi reports a definition's result at its return type */
static void wide_return_note(cc::Context *c, uint32_t s,
                             const cc::DeclarationSpecifiers *ds)
{
    cc::AstQualifiedType result = cc::type_at(c, c->syms[s].ty)->base;

    if (!cc::type_is_vector(c, result) || cc::type_size(c, result) <= 16)
        [[likely]]
        return;
    uint32_t loc = ds->loc;

    if (ds->tdef)
        loc = ds->tdef_loc;
    cc::psabi_site_note(c, cc::AstBuilderPsabiResult, s, loc);
}

CC_PRIVATE void declaration_parse(cc::Context *c, cc::IdList *out, bool file)
{
    cc::DeclarationSpecifiers ds{};
    uint32_t dbeg = cc::tok(c)->loc;
    bool attr_decl = cc::token_is(c, lex::LexTokenLeftSquare) &&
                     cc::token_peek(c, 1)->kind == lex::LexTokenLeftSquare;

    if (cc::token_is_keyword(c, cc::KW__Static_assert)) {
        cc::static_assert_parse(c);
        return;
    }
    if (!cc::declaration_specifiers_parse(c, &ds, true)) {
        if (attr_decl && cc::token_accept(c, lex::LexTokenSemicolon))
            return;
        int k = cc::token_peek(c, 1)->kind;

        if (file &&
            ((cc::token_is(c, lex::LexTokenIdentifier) &&
              !cc::token_keyword(cc::tok(c)) &&
              (k == lex::LexTokenLeftParen || k == lex::LexTokenSemicolon ||
               k == lex::LexTokenComma || k == lex::LexTokenEqual ||
               k == lex::LexTokenLeftSquare)) ||
             cc::token_is(c, lex::LexTokenStar))) {
            /* C89 implicit int: "f(x) { ... }", "x;" at file scope */
            memset(&ds, 0, sizeof(ds));
            ds.ty = cc::type_basic(cc::AstTypeInt);
            ds.loc = cc::tok(c)->loc;
            if (!c->o->implicit_int) {
                uint32_t i = 0;

                /* Context::tk holds 4 tokens: peek no further than tk[3] */
                while (
                    i < 3 &&
                    cc::token_peek(c, static_cast<int>(i))->kind ==
                        lex::LexTokenStar) /* clang: at the name in "*p = 1;" */
                    i++;
                cc::report_error(
                    c,
                    cc::token_peek(c, static_cast<int>(i))->kind ==
                            lex::LexTokenIdentifier
                        ? cc::token_peek(c, static_cast<int>(i))->loc
                        : ds.loc,
                    "type specifier missing, defaults to 'int'; ISO C99 and "
                    "later do not support implicit int [-Wimplicit-int]");
            }
        } else if (cc::token_is(c, lex::LexTokenIdentifier) &&
                   !cc::token_keyword(cc::tok(c))) {
            cc::declaration_specifiers_unknown_type_report(c, &ds, true);
        } else {
            cc::report_fatal(c, cc::tok(c)->loc, "expected identifier or '('");
        }
    }
    if (cc::token_accept(c, lex::LexTokenSemicolon)) {
        if (ds.constexpr_)
            cc::report_error(
                c, ds.loc,
                "constexpr can only be used in variable declarations");
        return;
    }
    for (;;) {
        cc::Declarator d{};
        uint32_t first = 0, nops = 0, s = 0;
        cc::AstQualifiedType t = 0;

        cc::declarator_parse(c, &d, false, &first, &nops);
        t = cc::declarator_apply(c, ds.ty, first, nops);
        if (ds.constexpr_ && !cc::type_is_function(c, t))
            t = cc::type_qualify(c, t, cc::AstQualifierConst);
        if (file) {
            cc::AstQualifiedType vm = t;

            while (cc::type_is_array(c, vm) ||
                   cc::type_kind(c, vm) == cc::AstTypePointer) {
                if (cc::type_at(c, vm)->flags & cc::AstTypeFlagVla) {
                    cc::report_error(c, d.loc,
                                     "variably modified type declaration not "
                                     "allowed at file scope");
                    ds.invalid = true;
                    break;
                }
                vm = cc::type_at(c, vm)->base;
            }
        }
        c->ndops = first;
        uint32_t label_loc = cc::asm_label_parse(c, &d.at);
        /* (clang: a register variable's register must be one the target has) */
        if (ds.sc == cc::AstStorageRegister && d.at.asmname &&
            !cc::asm_register_name_is_known(c, c->strs[d.at.asmname - 1].s))
            cc::report_error(c, label_loc, "unknown register name '%s' in asm",
                             c->strs[d.at.asmname - 1].s);
        else if (ds.sc == cc::AstStorageRegister && d.at.asmname)
            cc::register_variable_check(c, t, file, d.loc, &d.at);
        if ((file && (ds.sc == cc::AstStorageAuto ||
                      (ds.sc == cc::AstStorageRegister && !d.at.asmname))) &&
            d.name) [[unlikely]] {
            /* (GNU: a global register variable, "register T x asm("reg")", is fine) */
            /* (clang: the declaration is invalid; a function's at the declaration's start) */
            if (cc::type_is_function(c, t))
                cc::report_error(c, dbeg, "illegal storage class on function");
            else
                cc::report_error(
                    c, d.loc, "illegal storage class on file-scoped variable");
            ds.invalid = true;
        }
        cc::attribute_list_parse(c, &d.at);
        if (ds.auto_type) {
            uint32_t v = 0;

            if (!cc::token_is(c, lex::LexTokenEqual) && c->o->std == 23 &&
                d.name) {
                /* clang's text for C23 'auto' (vcc cannot tell it from __auto_type here) */
                cc::DeclarationSpecifiers d2 = ds;

                cc::report_error(c, d.loc,
                                 "declaration of variable '%.*s' with deduced "
                                 "type 'auto' requires an initializer",
                                 cc::identifier_length(d.name),
                                 cc::identifier_string(d.name));
                d2.auto_type = false, d2.invalid = true,
                d2.ty = cc::type_basic(cc::AstTypeInt);
                cc::declaration_bind(
                    c, &d2, &d, d2.ty,
                    file); /* (invalid: its uses say nothing more) */
                if (cc::token_accept(c, lex::LexTokenComma))
                    continue;
                cc::declaration_semicolon_expect(c, file);
                return;
            }
            cc::token_expect(c, lex::LexTokenEqual,
                             "'=' (__auto_type requires an initializer)");
            v = cc::conversion_decay(c, cc::assignment_parse(c));
            t = cc::ast_qualified_type(
                cc::ast_type_index(
                    cc::ast_type_unqualified(cc::node_at(c, v)->ty)),
                cc::ast_type_qualifiers(ds.ty) |
                    (ds.constexpr_ ? cc::AstQualifierConst : 0));
            {
                cc::DeclarationSpecifiers d2 = ds;

                d2.ty = t;
                s = cc::declaration_bind(c, &d2, &d, t, file);
            }
            if (ds.constexpr_) {
                c->syms[s].flags |= cc::AstSymbolFlagConstexpr;
                if (!cc::constexpr_type_is_valid(c, t))
                    cc::report_error(c, d.loc,
                                     "constexpr variable cannot have type '%s'",
                                     cc::tyname(c, t));
                cc::constexpr_conversion_check(c, v, t);
                if (!cc::constexpr_initializer_is_ok(c, v))
                    cc::report_error(c, d.loc,
                                     "constexpr variable '%.*s' must be "
                                     "initialized by a constant expression",
                                     cc::identifier_length(d.name),
                                     cc::identifier_string(d.name));
            }
            c->syms[s].body = v;
            c->syms[s].flags |= cc::AstSymbolFlagDefined;
            if (out) {
                uint32_t n = cc::node_new_operands(
                    c, cc::AstNodeDeclaration, cc::type_basic(cc::AstTypeVoid),
                    d.loc, s, v);

                cc::node_at(c, n)->aux =
                    1; /* inferred type: its bounds are evaluated by the initializer */
                cc::id_list_append(out, n);
            }
            if (cc::declaration_comma_typo(c))
                return;
            if (cc::token_accept(c, lex::LexTokenComma))
                continue;
            cc::declaration_semicolon_expect(c, file);
            return;
        }
        if (file && d.kr && cc::type_is_function(c, t) &&
            !cc::token_is(c, lex::LexTokenSemicolon) &&
            !cc::token_is(c, lex::LexTokenComma) &&
            !cc::token_is(c, lex::LexTokenEqual))
            cc::declaration_kr_parameters_parse(c, &d);
        else if (d.kr)
            cc::report_error(
                c, d.plb,
                "a parameter list without types is only allowed in "
                "a function definition");
        if (cc::type_kind(c, t) == cc::AstTypeSveBuiltin &&
            ds.sc != cc::AstStorageTypedef &&
            (file || ds.sc == cc::AstStorageStatic ||
             ds.sc == cc::AstStorageExtern || ds.thread)) {
            cc::report_error(c, d.loc,
                             "non-local variable with sizeless type '%s'",
                             cc::tyname(c, t));
            ds.invalid = true;
        }
        int errors = c->errors;
        s = cc::declaration_bind(c, &ds, &d, t, file);
        if (c->o->debug && !file && c->fn && ds.sc == cc::AstStorageStatic &&
            c->syms[s].kind == cc::AstSymbolVariable) [[unlikely]]
            cc::debug_owner_note(c, s, c->fn);
        if (ds.constexpr_) {
            if (c->syms[s].kind != cc::AstSymbolVariable)
                cc::report_error(
                    c, d.loc,
                    "constexpr can only be used in variable declarations");
            else {
                c->syms[s].flags |= cc::AstSymbolFlagConstexpr;
                if (file)
                    c->syms[s].sc = cc::
                        AstStorageStatic; /* C23: file-scope constexpr has internal linkage */
                if (!cc::constexpr_type_is_valid(c, t))
                    cc::report_error(c, d.loc,
                                     "constexpr variable cannot have type '%s'",
                                     cc::tyname(c, t));
            }
            if (ds.sc == cc::AstStorageExtern || ds.thread)
                cc::report_error(c, d.loc,
                                 "constexpr cannot be combined with extern or "
                                 "thread-local storage");
        }
        if (ds.invalid | d.invalid) [[unlikely]] {
            c->syms[s].flags |= cc::
                AstSymbolFlagInvalid; /* its type was an error: uses say nothing more */
            cc::report_delayed_bug(c, d.loc,
                                   "an invalid declaration without an error");
        }
        if (d.has_func && c->syms[s].kind == cc::AstSymbolFunction &&
            cc::type_is_function(c, c->syms[s].ty) &&
            d.npsyms == cc::type_at(c, c->syms[s].ty)->n) {
            c->syms[s].psyms = d.psyms + 1, c->syms[s].plb = d.plb,
            c->syms[s].ple = d.ple;
            for (uint32_t i = 0; (c->nnparam) && i < d.npsyms;
                 i++) /* a nonnull parameter: checked at calls */
                if (c->syms[c->lists[d.psyms + i]].flags &
                    cc::AstSymbolFlagNonnull)
                    c->syms[s].flags |= cc::AstSymbolFlagNonnull;
        }
        if (d.at.vecsize || ds.at.vecsize || d.at.mode || ds.at.mode ||
            d.at.fnabi || ds.at.fnabi)
            t = c->syms[s]
                    .ty; /* declare made it a vector / applied mode or ms_abi/sysv_abi: initialize that */
        if (cc::type_is_function(c, t) && ds.sc != cc::AstStorageStatic &&
            cc::is_microsoft_alloca(c, d.name)) [[unlikely]] {
            /* (another type than an earlier declaration's is reported) */
            if (c->errors == errors && !cc::has_type_of_alloca(c, t))
                cc::report_error(c, d.loc, "conflicting types for '%.*s'",
                                 cc::identifier_length(d.name),
                                 cc::identifier_string(d.name));
            else if (cc::token_is(c, lex::LexTokenLeftBrace))
                cc::report_error(c, d.loc,
                                 "definition of builtin function '%.*s'",
                                 cc::identifier_length(d.name),
                                 cc::identifier_string(d.name));
        }
        if (cc::type_is_function(c, t) &&
            cc::token_is(c, lex::LexTokenLeftBrace)) {
            if (!file)
                cc::report_fatal(c, cc::tok(c)->loc,
                                 "function definition is not allowed here");
            if ((c->syms[s].attrs &&
                 c->attr[c->syms[s].attrs].dll == cc::CcDllimport) &&
                !ds.inline_) [[unlikely]]
                cc::report_error(c, d.loc,
                                 "dllimport cannot be applied to non-inline "
                                 "function definition");
            cc::wide_return_note(c, s, &ds);
            if (cc::lazy_body_eligible(c, s, &d))
                cc::lazy_body_capture(c, s, &d);
            else
                cc::function_definition_parse(c, s, &d);
            return;
        }
        if ((file && d.has_func) && cc::type_is_function(c, t) &&
            !cc::token_is(c, lex::LexTokenSemicolon) &&
            !cc::token_is(c, lex::LexTokenComma) &&
            !cc::token_is(c, lex::LexTokenEqual) && !cc::token_at_asm(c) &&
            !cc::token_is_keyword(c, cc::KW___attribute__) &&
            !cc::token_is_keyword(c, cc::KW___attribute) &&
            !cc::token_is_declaration_start(c, cc::tok(c)))
            [[unlikely]] { /* a declaration next: the ';' is missing (cc_declaration_semicolon_expect) */
            /* clang: "int f(int x) return x; }": the '{' is missing */
            cc::report_error(
                c, cc::tok(c)->loc,
                "expected function body after function declarator");
            cc::recovery_skip_statement(c, true);
            return;
        }
        if (cc::token_accept(c, lex::LexTokenEqual)) {
            cc::Sym *y = &c->syms[s];
            /* int a[]: the size of an earlier declaration (the composite type), if it had one */
            cc::AstQualifiedType it = 0;
            if (cc::type_is_array(c, t) &&
                (cc::type_at(c, t)->flags & cc::AstTypeFlagIncomplete) &&
                cc::type_is_array(c, y->ty) &&
                !(cc::type_at(c, y->ty)->flags &
                  (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla))) {
                it = cc::ast_qualified_type(cc::ast_type_index(y->ty),
                                            cc::ast_type_qualifiers(t));
            } else {
                it = t;
            }
            bool st = file || ds.sc == cc::AstStorageStatic;
            uint32_t v = 0;
            int nerr = c->errors;
            uint32_t nconv0 = c->nconv;

            if (ds.sc == cc::AstStorageTypedef || cc::type_is_function(c, t))
                cc::report_error(c, d.loc, "illegal initializer");
            else if (y->attrs && c->attr[y->attrs].dll == cc::CcDllimport)
                [[unlikely]]
                cc::report_error(c, d.loc, "definition of dllimport data");
            if (!file && ds.sc == cc::AstStorageExtern)
                cc::report_error(c, d.loc,
                                 "declaration of block scope identifier with "
                                 "linkage cannot have an initializer");
            if (cc::type_at(c, t)->flags & cc::AstTypeFlagVla) [[unlikely]] {
                /* only = {} (C23, a GNU extension before): zero it at run time (emit gen_vla_decl) */
                if (cc::token_is(c, lex::LexTokenLeftBrace) &&
                    cc::token_peek(c, 1)->kind == lex::LexTokenRightBrace) {
                    cc::next(c), cc::next(c);
                    v = cc::node_new(c, cc::AstNodeZero, t, d.loc);
                } else if (cc::token_is(c, lex::LexTokenLeftBrace)) {
                    /* clang: at the outermost size, no range */
                    cc::report_error(
                        c, cc::node_at(c, cc::type_at(c, t)->n)->loc,
                        "variable-sized object may not be initialized");
                    cc::declaration_vla_initializer_skip(c);
                    v = 0;
                } else {
                    /* clang: at the name, the initializer underlined */
                    diag::Span r = cc::node_range(c, cc::assignment_parse(c));

                    cc::report(c, "error", d.loc, &r, 1, nullptr, 0,
                               "variable-sized object may not be initialized");
                    v = 0;
                }
            } else if (!file && ds.sc != cc::AstStorageExtern &&
                       ds.sc != cc::AstStorageTypedef &&
                       !cc::type_is_function(c, t) &&
                       !cc::type_is_array(c, t) && !cc::type_complete(c, t)) {
                /* clang: the variable is invalid, its initializer not checked */
                cc::report_error(c, d.loc, "variable has incomplete type '%s'",
                                 cc::tyname(c, t));
                c->syms[s].flags |= cc::AstSymbolFlagInvalid;
                if (cc::type_is_record(c, t) ||
                    cc::type_kind(c, t) == cc::AstTypeEnum)
                    cc::report_note(
                        c, c->types.tags[cc::type_at(c, t)->aux].loc,
                        "forward declaration of '%s'", cc::tyname(c, t));
                if (cc::token_is(c, lex::LexTokenLeftBrace))
                    cc::declaration_vla_initializer_skip(c);
                else
                    (void)cc::assignment_parse(c);
                v = 0;
            } else {
                uint8_t sw = c->cv_what;
                uint32_t sl = c->cv_loc;

                c->cv_what = cc::CcConversionContextInitializer,
                c->cv_loc = d.loc;
                c->syms[s].defloc = d.loc;
                uint16_t nr0 = c->syms[s].nref;

                uint32_t saved_constexpr = c->constexpr_init;

                if (ds.constexpr_) {
                    c->constexpr_init = s;
                } else {
                    c->constexpr_init = 0;
                }
                c->defer_rt = st || ds.constexpr_, c->ndefer = 0;
                v = cc::initializer_parse(c, &it, st);
                c->constexpr_init = saved_constexpr;
                if (c->syms[s].nref != nr0 && !st)
                    c->uv_any |= 2; /* (a self-reference: -Wuninitialized) */
                c->defer_rt = 0;
                c->cv_what = sw, c->cv_loc = sl;
            }
            y = &c->syms[s];
            if (cc::ast_type_index(it) != cc::ast_type_index(t)) {
                /* array size from the initializer */
                y->ty = cc::ast_qualified_type(cc::ast_type_index(it),
                                               cc::ast_type_qualifiers(y->ty));
            }
            if (cc::type_is_record(c, it) && !cc::type_complete(c, it))
                [[unlikely]] {
                y->flags |= cc::
                    AstSymbolFlagInvalid; /* initializer said so: its uses are silent */
                cc::report_delayed_bug(
                    c, d.loc, "an incomplete initializer without an error");
            }
            if (y->body && file) {
                cc::report_error(c, d.loc, "redefinition of '%.*s'",
                                 cc::identifier_length(d.name),
                                 cc::identifier_string(d.name));
                cc::report_note(c, y->loc, "previous definition is here");
            }
            y->body = v;
            y->flags |= cc::AstSymbolFlagDefined;
            if (ds.constexpr_ && c->errors == nerr &&
                !cc::constexpr_initializer_is_ok(c, v))
                cc::report_error(
                    c, d.loc,
                    "constexpr variable '%.*s' must be initialized "
                    "by a constant expression",
                    cc::identifier_length(d.name),
                    cc::identifier_string(d.name));
            {
                uint32_t bad = 0;

                /* not after an error in the initializer (clang: no follow-on error), but after
				   conversion errors, which are clang's warnings defaulting to errors */
                bool ok = true;

                if (st && !ds.constexpr_ && v &&
                    static_cast<uint32_t>(c->errors) - c->nconv ==
                        static_cast<uint32_t>(nerr) - nconv0) {
                    c->sie = c->errors != nerr;
                    ok = cc::initializer_static_is_ok(c, y->ty, v, &bad);
                    c->sie = false;
                }
                if (!ok) {
                    diag::Span r = cc::node_range(c, bad);

                    cc::report(
                        c, "error", cc::expression_location(c, bad), &r, 1,
                        nullptr, 0,
                        "initializer element is not a compile-time constant");
                    /* the runtime-behaviour warnings only for an initializer that runs (not a constant) */
                    for (int k = 0; k < c->ndefer; k++)
                        cc::report_warning(
                            c, "division-by-zero", true, nullptr,
                            c->defer[k].loc, &c->defer[k].r, 1, nullptr, 0,
                            "%s by zero is undefined",
                            c->defer[k].rem ? "remainder" : "division");
                }
                c->ndefer = 0;
            }
            y = &c->syms[s];
            if (out && !st) {
                uint32_t n = cc::node_new_operands(
                    c, cc::AstNodeDeclaration, cc::type_basic(cc::AstTypeVoid),
                    d.loc, s, v);

                cc::id_list_append(out, n);
            }
        } else {
            cc::Sym *y = &c->syms[s];

            if (ds.constexpr_ && y->kind == cc::AstSymbolVariable)
                cc::report_error(
                    c, d.loc,
                    "constexpr variable '%.*s' must be initialized "
                    "by a constant expression",
                    cc::identifier_length(d.name),
                    cc::identifier_string(d.name));
            if (y->kind == cc::AstSymbolVariable &&
                ds.sc != cc::AstStorageExtern &&
                ds.sc != cc::AstStorageTypedef) {
                if (file &&
                    (y->attrs && c->attr[y->attrs].dll == cc::CcDllimport &&
                     !(y->flags & cc::AstSymbolFlagDefined))) [[unlikely]] {
                    if (y->sc == cc::AstStorageNone) {
                        y->sc = cc::AstStorageExtern;
                    }
                } /* Windows: dllimport int x; declares, as extern */
                else if (file)
                    y->flags |= cc::AstSymbolFlagTentative;
                else if (!cc::type_complete(c, y->ty) &&
                         ds.sc != cc::AstStorageStatic) {
                    if (cc::type_is_array(c, y->ty))
                        cc::report_error(
                            c, d.loc,
                            "definition of variable with array type needs an "
                            "explicit size or an initializer");
                    else if (!cc::type_is_void(
                                 c, y->ty)) { /* void: declare said so */
                        cc::report_error(c, d.loc,
                                         "variable has incomplete type '%s'",
                                         cc::tyname(c, y->ty));
                        cc::report_forward_note(c, y->ty);
                    }
                    y->flags |= cc::AstSymbolFlagInvalid;
                }
                if (out && (y->sc == cc::AstStorageAuto ||
                            y->sc == cc::AstStorageRegister)) {
                    uint32_t n = cc::node_new_operands(
                        c, cc::AstNodeDeclaration,
                        cc::type_basic(cc::AstTypeVoid), d.loc, s, 0);

                    cc::id_list_append(out, n);
                    if (cc::uninitialized_is_tracked(c, y->ty)) {
                        c->uv_any |= 1;
                        y->flags |= cc::AstSymbolFlagUninitializedPending;
                        if (c->nuv < 64)
                            c->uvc[c->nuv] = c->cnd, c->uv[c->nuv++] = s;
                    }
                }
            }
        }
        if (out && ds.sc == cc::AstStorageTypedef) {
            for (cc::AstQualifiedType vm = t;
                 cc::type_is_array(c, vm) || cc::type_is_pointer(c, vm);
                 vm = cc::type_at(c, vm)->base)
                if (cc::type_at(c, vm)->flags & cc::AstTypeFlagVla) {
                    cc::id_list_append(out, cc::node_new_operands(
                                                c, cc::AstNodeDeclaration,
                                                cc::type_basic(cc::AstTypeVoid),
                                                d.loc, s, 0));
                    break;
                }
        }
        if (c->syms[s].kind ==
            cc::AstSymbolVariable) /* the declaration's range, for notes */
            c->syms[s].plb = dbeg, c->syms[s].ple = c->prevloc;
        if (cc::declaration_comma_typo(c))
            return;
        if (cc::token_accept(c, lex::LexTokenComma))
            continue;
        cc::declaration_semicolon_expect(c, file);
        return;
    }
}

} // namespace cc
