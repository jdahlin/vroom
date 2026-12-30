/* vcc front end: struct, union and enum bodies */
module;

#include "port/jump.h"
#include <algorithm>
#include <array>
#include <setjmp.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

constinit thread_local RecordScratch record_scratch_thread;

static void record_scratch_grow(RecordScratch *x, uint32_t need)
{
    x->fs.resize_for_overwrite(need);
    x->fa.resize_for_overwrite(need);
    x->fp.resize_for_overwrite(need);
}

/* clang: a member declaration not ended by ';': a warning before the '}' (on as if it
   were there), else an error and the rest of the member skipped */
static VNOINLINE VCOLD void record_member_semicolon_expect(Context *c)
{
    uint32_t e = pp::token_end_find(c->p, c->previous.loc);
    diag::Fixit fx = {.b = e,
                      .e = e,
                      .s = ";",
                      .app =
                          static_cast<uint8_t>(token_semicolon_approximate(c))};
    bool end = token_is(c, lex::LexTokenRightBrace);

    const char *what = nullptr;
    if (end) {
        what = "warning";
    } else {
        what = "error";
    }
    report(c, what, e, nullptr, 0, &fx, 1,
           "expected ';' at end of declaration list");
    if (!end)
        recovery_skip_semicolon(c);
}

VNOINLINE void record_body_parse(Context *c, uint32_t ti)
{
    RecordScratch *x = &record_scratch_thread;
    uint32_t base = x->n, nf = 0;
    Field *fs = nullptr;
    Tag *r = nullptr;
    Attrs post = {};

    /* A member's declaration specifiers can recursively define another record
	 * before reaching the declarator's own stack guard. Do not recover within
	 * an enclosing record while the C stack is still exhausted. */
    if (port::stack_guard_low()) {
        report_error(c, tok(c)->loc, "record nested too deeply");
        longjmp(c->bail, 1);
    }
    replay_tag_write(c, ti);
    c->types.tags[ti].flags |= AstRecordFlagBeingDefined;
    c->in_struct++;
    token_expect(c, lex::LexTokenLeftBrace, "'{'");
    RecoveryPoint rv{};

    recovery_save(c, &rv);
    if (VSETJMP(rv.jb)) {
        recovery_restore(
            c, &rv,
            CcRecoveryBlock); /* after a parse error: on with the next member */
        nf = x->n - base;
    }
    while (!token_is(c, lex::LexTokenRightBrace)) {
        DeclarationSpecifiers ds{};

        /* (of the member before) */
        c->in_extension = rv.in_extension;
        if (token_is_keyword(c, KW___extension__)) {
            next(c);
            c->in_extension++;
        }
        if (token_is(c, lex::LexTokenEof)) {
            report_error(c, pp::token_end_find(c->p, c->previous.loc),
                         "expected '}'");
            longjmp(c->bail, 1);
        }
        if (token_is(c, lex::LexTokenSemicolon)) {
            report_extension(
                at_removable_token(c, ";"), "extra-semi",
                warning_group_pedantic, tok(c)->loc, "extra ';' inside a %s",
                c->types.tags[ti].flags & AstRecordFlagUnion ? "union"
                                                             : "struct");
            next(c);
            continue;
        }
        if (token_is_keyword(c, KW__Static_assert)) {
            static_assert_parse(c);
            continue;
        }
        if (!declaration_specifiers_parse(c, &ds, false)) {
            int k = token_peek(c, 1)->kind;

            if (!token_is(c, lex::LexTokenIdentifier))
                report_fatal(c, tok(c)->loc, "expected member declaration");
            if (!token_keyword(tok(c)) &&
                (k == lex::LexTokenComma || k == lex::LexTokenSemicolon ||
                 k == lex::LexTokenColon)) {
                /* clang: "struct { a, b; }": int members */
                report_error(c, tok(c)->loc,
                             "type name requires a specifier or qualifier");
                memset(&ds, 0, sizeof(ds));
                ds.ty = type_basic(AstTypeInt);
                ds.loc = tok(c)->loc;
                ds.invalid = true;
            } else {
                declaration_specifiers_unknown_type_report(c, &ds, false);
            }
        }
        if (token_is(c, lex::LexTokenSemicolon)) {
            /* anonymous struct/union member (written as one: a typedef name of an unnamed
			 * record declares nothing, as in clang); with -fms-anonymous-structs also a
			 * tagged or typedef'd complete record */
            if (type_is_record(c, ds.ty) &&
                ((!c->types.tags[type_at(c, ds.ty)->aux].name && !ds.tdef) ||
                 (c->o->ms_anon && type_complete(c, ds.ty)))) {
                if (nf >= (1u << 20))
                    report_fatal(c, ds.loc, "too many members");
                if (base + nf >= x->fs.size())
                    record_scratch_grow(x, base + nf + 1);
                x->fs[base + nf] =
                    VCC_LITERAL(Field, .ty = ds.ty, .loc = ds.loc);
                if (ds.at.aligned > ds.align) {
                    x->fa[base + nf] = ds.at.aligned;
                } else {
                    x->fa[base + nf] = ds.align;
                }
                x->fp[base + nf] = ds.at.packed;
                x->n = base + ++nf;
            }
            next(c);
            continue;
        }
        for (;;) {
            Declarator d{};
            uint32_t first = 0, nops = 0;
            AstQualifiedType t = ds.ty;
            Field f = {.name = 0};

            if (!token_is(c, lex::LexTokenColon)) {
                declarator_parse(c, &d, false, &first, &nops);
                t = declarator_apply(c, ds.ty, first, nops);
                c->ndops = first;
            } else {
                memset(&d, 0, sizeof(d));
                d.loc = tok(c)->loc;
            }
            f.name = d.name;
            f.loc = d.loc;
            if (token_accept(c, lex::LexTokenColon)) {
                I128 w = 0;
                uint32_t wn = 0;
                uint64_t bits = type_kind(c, t) == AstTypeBool
                                    ? 1
                                    : type_integer_bits(c, t);
                diag::Span wr{};

                constant_expression_parse(c, &w, &wn);
                wr = wn ? node_range(c, wn)
                        : VCC_LITERAL(diag::Span, d.loc, d.loc);
                if (!type_complete(c, t))
                    ; /* clang: only "field has incomplete type", below */
                else if (!type_is_integer(c, t))
                    report(c, "error", d.loc, &wr, 1, nullptr, 0,
                           "bit-field '%.*s' has non-integral type '%s'",
                           identifier_length(d.name), identifier_string(d.name),
                           tyname(c, t));
                if (!type_complete(c, t))
                    w = 0;
                else if (w < 0)
                    report_error(
                        c, d.loc, "bit-field '%.*s' has negative width (%lld)",
                        identifier_length(d.name), identifier_string(d.name),
                        static_cast<long long>(w)),
                        w = 0;
                else if (static_cast<uint64_t>(w) > bits) {
                    if (bits == 1)
                        report_error(c, d.loc,
                                     "width of bit-field '%.*s' (%lld bits) "
                                     "exceeds the width of its type (1 bit)",
                                     identifier_length(d.name),
                                     identifier_string(d.name),
                                     static_cast<long long>(w));
                    else
                        report_error(
                            c, d.loc,
                            "width of bit-field '%.*s' (%lld bits) exceeds the "
                            "width of its type (%llu bits)",
                            identifier_length(d.name),
                            identifier_string(d.name),
                            static_cast<long long>(w),
                            static_cast<unsigned long long>(bits));
                    w = 0;
                } else if (w == 0 && d.name)
                    report(c, "error", d.loc, &wr, 1, nullptr, 0,
                           "named bit-field '%.*s' has zero width",
                           identifier_length(d.name),
                           identifier_string(d.name));
                f.bitfield = 1;
                f.width = static_cast<uint16_t>(w);
            }
            attribute_list_parse(c, &d.at);
            attribute_merge(&d.at, &ds.at);
            if (d.at.mode) {
                int k = attribute_mode_kind(c, d.at.mode, type_is_signed(c, t));

                if (k)
                    t = type_basic(k);
            }
            if (d.at.vecsize)
                t = declarator_vector_attribute_apply(c, t, d.at.vecsize,
                                                      d.loc);
            f.ty = t;
            f.tdef = typedef_sugar_declared(c, ds.tdef, ds.ty, t);
            f.counted_by = d.at.counted_by;
            f.depr = d.at.depr ? attribute_new(c, &d.at) : 0;
            if (type_is_function(c, t))
                report_error(c, d.loc, "field '%.*s' declared as a function",
                             identifier_length(d.name),
                             identifier_string(d.name));
            else if (type_kind(c, t) == AstTypeSveBuiltin) {
                report_error(c, d.loc, "field has sizeless type '%s'",
                             tyname(c, t));
                f.invalid = 1;
            } else if (!ds.invalid && !type_complete(c, t) &&
                       !(type_is_array(c, t) &&
                         (type_at(c, t)->flags & AstTypeFlagIncomplete))) {
                report_error(c, d.loc, "field has incomplete type '%s'",
                             tyname(c, t));
                report_forward_note(c, t);
                f.invalid = 1;
                /* a record that contains itself would send initializers
                 * into infinite brace elision */
                f.ty = type_basic(AstTypeInt);
            }
            if (ds.invalid)
                f.invalid = 1;
            if (nf >= (1u << 20))
                report_fatal(c, d.loc, "too many members");
            for (uint32_t i = 0; f.name && i < nf; i++)
                if (x->fs[base + i].name == f.name) {
                    report_error(c, d.loc, "duplicate member '%.*s'",
                                 identifier_length(f.name),
                                 identifier_string(f.name));
                    report_note(c, x->fs[base + i].loc,
                                "previous declaration is here");
                    break;
                }
            if (base + nf >= x->fs.size())
                record_scratch_grow(x, base + nf + 1);
            if (d.at.aligned > ds.align) {
                x->fa[base + nf] = d.at.aligned;
            } else {
                x->fa[base + nf] = ds.align;
            }
            x->fp[base + nf] = d.at.packed;
            x->fs[base + nf] = f;
            x->n = base + ++nf;
            if (!token_accept(c, lex::LexTokenComma))
                break;
        }
        if (!token_accept(c, lex::LexTokenSemicolon)) [[unlikely]]
            record_member_semicolon_expect(c);
    }
    recovery_pop(c, &rv);
    c->in_extension = rv.in_extension;
    next(c);
    c->in_struct--;
    attribute_list_parse(c, &post);
    r = &c->types.tags[ti];
    r->f = static_cast<Field *>(heap_allocate(c, (nf + 1) * sizeof(Field)));
    std::ranges::copy(x->fs.begin() + base, x->fs.begin() + base + nf, r->f);
    fs = r->f;
    r->nfield = nf;
    tag_deprecate(c, ti, &post);
    r = &c->types.tags[ti];
    if (post.ms_struct)
        r->flags |= AstRecordFlagMsStruct;
    if (post.gcc_struct)
        r->flags |= AstRecordFlagGccStruct;
    if (post.packed)
        r->flags |= AstRecordFlagPacked;
    common::keep_max(r->maxalign, post.aligned);
    if (post.transparent)
        c->types.ty[r->ty].flags |= AstTypeFlagTransparent;
    for (uint32_t i = 0; i < nf; i++)
        if (type_is_array(c, fs[i].ty) &&
            (type_at(c, fs[i].ty)->flags & AstTypeFlagIncomplete)) {
            if (!(r->flags & AstRecordFlagUnion) && i + 1 < nf) {
                report_error(c, fs[i].loc,
                             "flexible array member '%.*s' with type '%s' "
                             "is not at the end of struct",
                             identifier_length(fs[i].name),
                             identifier_string(fs[i].name),
                             tyname(c, fs[i].ty));
                report_note(c, fs[i + 1].loc, "next field declaration is here");
            }
            r->flags |= AstRecordFlagFlexible;
        }
    layout_record(c, r, x->fa.data() + base, x->fp.data() + base);
    r->flags = (r->flags | AstRecordFlagComplete) &
               ~static_cast<uint32_t>(AstRecordFlagBeingDefined);
    x->n = base;
}

void enum_body_parse(Context *c, uint32_t ti, Attrs *after, uint32_t loc)
{
    I128 v = -1, mn = 0, mx = 0;
    bool any = false;
    IdList cs{};
    AstQualifiedType fixed = 0;

    replay_tag_write(c, ti);
    id_list_init(c, &cs);
    if (token_accept(c, lex::LexTokenColon)) {
        DeclarationSpecifiers ds{};
        uint32_t baseloc = tok(c)->loc, colon = c->previous.loc;
        Tag *r = &c->types.tags[ti];
        AstQualifiedType old = c->types.ty[r->ty].base;

        if (!declaration_specifiers_parse(c, &ds, false))
            report_fatal(c, baseloc, "expected an integer underlying type");
        fixed = ds.ty;
        if (type_at(c, fixed)->flags & AstTypeFlagAtomic) {
            report_error(c, baseloc,
                         "atomic enumeration underlying type is not supported");
            fixed = ast_qualified_type(type_at(c, fixed)->n,
                                       ast_type_qualifiers(fixed));
        }
        if (!type_is_integer(c, fixed) || type_kind(c, fixed) == AstTypeEnum ||
            (type_kind_is_integer(type_kind(c, fixed)) &&
             type_at(c, fixed)->n)) {
            report_error(c, baseloc, "'%s' is an invalid underlying type",
                         tyname(c, fixed));
            fixed = type_basic(AstTypeInt);
        }
        if (ast_type_qualifiers(fixed))
            report_warning(
                c, "ignored-qualifiers", true, nullptr, baseloc, nullptr, 0,
                nullptr, 0,
                "qualifiers in enumeration underlying type are ignored");
        fixed = ast_type_unqualified(fixed);
        if ((r->flags & AstRecordFlagEnumDeclared) &&
            !(r->flags & AstRecordFlagEnumFixed)) {
            report_error(c, loc,
                         "enumeration previously declared with nonfixed "
                         "underlying type");
            report_note(c, r->loc, "previous declaration is here");
        } else if ((r->flags & AstRecordFlagEnumFixed) &&
                   !type_is_compatible(c, fixed, old)) {
            report_error(c, loc,
                         "enumeration redeclared with different underlying "
                         "type '%s' (was '%s')",
                         tyname(c, fixed), tyname(c, old));
            report_note(c, r->loc, "previous declaration is here");
        }
        r->flags |= AstRecordFlagEnumFixed | AstRecordFlagComplete;
        c->types.ty[r->ty].base = fixed;
        c->types.ty[r->ty].size = r->size = type_size(c, fixed);
        c->types.ty[r->ty].align = r->align = type_alignment(c, fixed);
        if (c->o->std != 23)
            report_extension(c, "c23-extensions", warning_group_pedantic, loc,
                             "enumeration types with a fixed underlying "
                             "type are a C23 extension");
        else {
            static const auto compat_groups = std::to_array<const char *const>(
                {"pre-c23-compat-pedantic", nullptr});
            report_warning(c, "pre-c23-compat", false, compat_groups.data(),
                           loc, nullptr, 0, nullptr, 0,
                           "enumeration types with a fixed underlying type "
                           "are incompatible with C standards before C23");
        }
        if (!token_is(c, lex::LexTokenLeftBrace)) {
            if (!token_is(c, lex::LexTokenSemicolon))
                report_error(c, colon,
                             "non-defining declaration of enumeration with "
                             "a fixed underlying type must be standalone "
                             "[-Welaborated-enum-base]");
            return;
        }
    } else if (c->types.tags[ti].flags & AstRecordFlagEnumFixed) {
        report_error(
            c, loc,
            "enumeration previously declared with fixed underlying type");
        report_note(c, c->types.tags[ti].loc, "previous declaration is here");
        fixed = c->types.ty[c->types.tags[ti].ty].base;
    }
    if (c->types.tags[ti].flags & AstRecordFlagEnumDefined) {
        report_error(c, loc, "redefinition of enumeration");
        report_note(c, c->types.tags[ti].loc, "previous definition is here");
    }
    token_expect(c, lex::LexTokenLeftBrace, "'{'");
    c->types.tags[ti].flags |= AstRecordFlagBeingDefined;
    while (!token_is(c, lex::LexTokenRightBrace)) {
        uint32_t name = 0, loc2 = 0, s = 0;
        Attrs ea = {};

        if (!token_is(c, lex::LexTokenIdentifier) || token_keyword(tok(c)))
            report_fatal(c, tok(c)->loc, "expected identifier");
        name = tok(c)->id;
        loc2 = tok(c)->loc;
        next(c);
        attribute_list_parse(c, &ea);
        bool explicit_value = token_accept(c, lex::LexTokenEqual);
        if (explicit_value)
            constant_expression_parse(c, &v, nullptr);
        else
            v++;
        if (fixed) {
            unsigned bits =
                type_kind(c, fixed) == AstTypeBool
                    ? 1
                    : static_cast<unsigned>(type_size(c, fixed)) * 8;
            bool sign = type_is_signed(c, fixed);
            I128 lo = 0;
            if (sign && bits < 128) {
                lo = -(static_cast<I128>(1) << (bits - 1));
            } else {
                lo = 0;
            }
            U128 hi = 0;
            if (bits == 128) {
                hi = ~static_cast<U128>(0) >> sign;
            } else {
                hi = (static_cast<U128>(1) << (bits - sign)) - 1;
            }

            if (bits < 128 &&
                (v < lo || (v >= 0 && static_cast<U128>(v) > hi))) {
                if (explicit_value)
                    report_error(c, loc2,
                                 "enumerator value is not representable in "
                                 "underlying type '%s'",
                                 tyname(c, fixed));
                else {
                    std::array<char, 48> b{};
                    format_i128(b.data(), sizeof b, v);
                    report_error(c, loc2,
                                 "enumerator value %s is not representable "
                                 "in underlying type '%s'",
                                 b.data(), tyname(c, fixed));
                }
            }
        }
        if (!any || v < mn)
            mn = v;
        if (!any || v > mx)
            mx = v;
        any = true;
        {
            uint32_t o = symbol_lookup(c, name);

            if (o && c->syms[o].depth == c->depth &&
                c->syms[o].kind != CcSymbolNamespaceTag) {
                if (c->syms[o].kind == AstSymbolEnumerator)
                    report_error(c, loc2, "redefinition of enumerator '%.*s'",
                                 identifier_length(name),
                                 identifier_string(name));
                else
                    report_error(
                        c, loc2,
                        "redefinition of '%.*s' as different kind of symbol",
                        identifier_length(name), identifier_string(name));
                report_note(c, c->syms[o].loc, "previous definition is here");
            }
        }
        if (!fixed && (v < INT32_MIN || v > INT32_MAX) && c->o->std != 23)
            [[unlikely]] {
            std::array<char, 48> b{};

            format_i128(b.data(), sizeof b, v);
            report_extension(c, "c23-extensions", warning_group_pedantic, loc2,
                             "enumerator value which exceeds the range of "
                             "'int' is a C23 extension "
                             "(%s is too %s)",
                             b.data(), v < 0 ? "small" : "large");
        }
        s = symbol_new(
            c, AstSymbolEnumerator, name,
            fixed ? ast_qualified_type(c->types.tags[ti].ty, 0)
            : v >= INT32_MIN && v <= INT32_MAX ? type_basic(AstTypeInt)
            : v >= 0 && v <= UINT32_MAX        ? type_basic(AstTypeUnsignedInt)
            : v >= INT64_MIN && v <= INT64_MAX
                ? type_basic(integer_64_kind(c, false))
                : type_basic(integer_64_kind(c, true)),
            loc2);
        if (ea.depr) [[unlikely]]
            attribute_apply_symbol(c, &c->syms[s], &ea);
        c->syms[s].val = static_cast<int64_t>(v);
        symbol_bind(c, s);
        scope_prototype_bindings_save(c, s);
        id_list_append(&cs, s);
        if (!token_accept(c, lex::LexTokenComma))
            break;
    }
    token_expect(c, lex::LexTokenRightBrace, "'}'");
    attribute_list_parse(c, after);
    {
        AstQualifiedType best = 0;
        Ctype *et = &c->types.ty[c->types.tags[ti].ty];

        if (fixed) {
            best = ast_type_unqualified(fixed);
        } else if (after->packed || c->o->short_enums) {
            if (mn < 0) {
                if (mn >= INT8_MIN && mx <= INT8_MAX) {
                    best = type_basic(AstTypeSignedChar);
                } else if (mn >= INT16_MIN && mx <= INT16_MAX) {
                    best = type_basic(AstTypeShort);
                } else if (mn >= INT32_MIN && mx <= INT32_MAX) {
                    best = type_basic(AstTypeInt);
                } else {
                    best = type_basic(integer_64_kind(c, false));
                }
            } else {
                if (mx <= UINT8_MAX) {
                    best = type_basic(AstTypeUnsignedChar);
                } else if (mx <= UINT16_MAX) {
                    best = type_basic(AstTypeUnsignedShort);
                } else if (mx <= UINT32_MAX) {
                    best = type_basic(AstTypeUnsignedInt);
                } else {
                    best = type_basic(integer_64_kind(c, true));
                }
            }
        } else if (mn < 0) {
            if (mn >= INT32_MIN && mx <= INT32_MAX) {
                best = type_basic(AstTypeInt);
            } else {
                best = type_basic(integer_64_kind(c, false));
            }
        } else {
            if (mx <= UINT32_MAX) {
                best = type_basic(AstTypeUnsignedInt);
            } else {
                best = type_basic(integer_64_kind(c, true));
            }
        }
        et->base = best;
        et->size = type_size(c, best);
        et->align = type_alignment(c, best);
        c->types.tags[ti].flags =
            (c->types.tags[ti].flags | AstRecordFlagComplete |
             AstRecordFlagEnumDefined) &
            ~static_cast<uint32_t>(AstRecordFlagBeingDefined);
        c->types.tags[ti].size = et->size;
        c->types.tags[ti].align = et->align;
        /* clang: if every value fits int the enumerators are int, else all of
		 * them have the enumerated type */
        for (auto entry : cs) {
            Sym *y = &c->syms[entry];

            if (fixed || mn < INT32_MIN || mx > INT32_MAX)
                y->ty = ast_qualified_type(c->types.tags[ti].ty, 0);
            else
                y->ty = type_basic(AstTypeInt);
        }
        c->types.tags[ti].enums = id_list_freeze(c, &cs);
        c->types.tags[ti].nenum = cs.size();
    }
}

} // namespace cc

} // extern "C++"
