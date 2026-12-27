/* vcc front end: struct, union and enum bodies */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "common/attributes.h"
#include "common/literal.h"
#include "cc-internal.h"
#include "common/span.h"
#include "common/fail.h"

namespace cc
{

thread_local cc::RecordScratch record_scratch_thread;

static void record_scratch_grow(cc::RecordScratch *x, uint32_t need)
{
    uint32_t cap = 0;
    if (x->cap) {
        cap = x->cap;
    } else {
        cap = 1024;
    }

    while (cap < need)
        cap *= 2;
    x->fs = static_cast<cc::Field *>(realloc(x->fs, cap * sizeof(cc::Field)));
    x->fa = static_cast<uint32_t *>(realloc(x->fa, cap * sizeof(uint32_t)));
    x->fp = static_cast<uint8_t *>(realloc(x->fp, cap));
    if (!x->fs || !x->fa || !x->fp) {
        common::out_of_memory();
    }
    x->cap = cap;
}

/* clang: a member declaration not ended by ';': a warning before the '}' (on as if it
   were there), else an error and the rest of the member skipped */
static VNOINLINE VCOLD void record_member_semicolon_expect(cc::Context *c)
{
    uint32_t e = pp::token_end_find(c->p, c->prevloc);
    pp::DiagFixit fx = {
        .b = e,
        .e = e,
        .s = ";",
        .app = static_cast<uint8_t>(cc::token_semicolon_approximate(c))};
    bool end = cc::token_is(c, lex::LexTokenRightBrace);

    const char *what = nullptr;
    if (end) {
        what = "warning";
    } else {
        what = "error";
    }
    cc::report(c, what, e, nullptr, 0, &fx, 1,
               "expected ';' at end of declaration list");
    if (!end)
        cc::recovery_skip_semicolon(c);
}

VNOINLINE CC_PRIVATE void record_body_parse(cc::Context *c, uint32_t ti)
{
    cc::RecordScratch *x = &cc::record_scratch_thread;
    uint32_t base = x->n, nf = 0;
    cc::Field *fs = nullptr;
    cc::Tag *r = nullptr;
    Attrs post = {};

    /* A member's declaration specifiers can recursively define another record
	 * before reaching the declarator's own stack guard. Do not recover within
	 * an enclosing record while the C stack is still exhausted. */
    if (port::stack_guard_low()) {
        cc::report_error(c, cc::tok(c)->loc, "record nested too deeply");
        longjmp(c->bail, 1);
    }
    CC_REPLAY_TAG_WRITE_LOG(c, ti);
    c->types.tags[ti].flags |= cc::AstRecordFlagBeingDefined;
    c->in_struct++;
    cc::token_expect(c, lex::LexTokenLeftBrace, "'{'");
    cc::RecoveryPoint rv;

    if (CC_RECOVERY_ARM(c, &rv)) {
        cc::recovery_restore(
            c, &rv,
            cc::CcRecoveryBlock); /* after a parse error: on with the next member */
        nf = x->n - base;
    }
    const int enclosing_extension = c->in_extension;
    for (;;) {
        cc::DeclarationSpecifiers ds;

        c->in_extension = enclosing_extension; /* (the last member's ended) */
        if (cc::token_is(c, lex::LexTokenRightBrace))
            break;
        while (cc::token_is_keyword(c, cc::KW___extension__)) {
            cc::next(c);
            c->in_extension++;
        }
        if (cc::token_is(c, lex::LexTokenEof)) {
            cc::report_error(c, pp::token_end_find(c->p, c->prevloc),
                             "expected '}'");
            longjmp(c->bail, 1);
        }
        if (cc::token_is(c, lex::LexTokenSemicolon)) {
            CC_REPORT_EXTENSION_DELETE(
                c, ";", cc::tok(c)->flags, "extra-semi",
                cc::warning_group_pedantic, cc::tok(c)->loc,
                "extra ';' inside a %s",
                c->types.tags[ti].flags & cc::AstRecordFlagUnion ? "union"
                                                                 : "struct");
            cc::next(c);
            continue;
        }
        if (cc::token_is_keyword(c, cc::KW__Static_assert)) {
            cc::static_assert_parse(c);
            continue;
        }
        if (!cc::declaration_specifiers_parse(c, &ds, false)) {
            int k = cc::token_peek(c, 1)->kind;

            if (!cc::token_is(c, lex::LexTokenIdentifier))
                cc::report_fatal(c, cc::tok(c)->loc,
                                 "expected member declaration");
            if (!cc::token_keyword(cc::tok(c)) &&
                (k == lex::LexTokenComma || k == lex::LexTokenSemicolon ||
                 k == lex::LexTokenColon)) {
                /* clang: "struct { a, b; }": int members */
                cc::report_error(c, cc::tok(c)->loc,
                                 "type name requires a specifier or qualifier");
                memset(&ds, 0, sizeof(ds));
                ds.ty = cc::type_basic(cc::AstTypeInt);
                ds.loc = cc::tok(c)->loc;
                ds.invalid = true;
            } else {
                cc::declaration_specifiers_unknown_type_report(c, &ds, false);
            }
        }
        if (cc::token_is(c, lex::LexTokenSemicolon)) {
            /* anonymous struct/union member (written as one: a typedef name of an unnamed
			 * record declares nothing, as in clang); with -fms-anonymous-structs also a
			 * tagged or typedef'd complete record */
            if (cc::type_is_record(c, ds.ty) &&
                ((!c->types.tags[AST_TYPE(c, ds.ty)->aux].name && !ds.tdef) ||
                 (c->o->ms_anon && cc::type_complete(c, ds.ty)))) {
                if (nf >= (1u << 20))
                    cc::report_fatal(c, ds.loc, "too many members");
                if (base + nf >= x->cap)
                    cc::record_scratch_grow(x, base + nf + 1);
                x->fs[base + nf] =
                    VCC_LITERAL(cc::Field, .ty = ds.ty, .loc = ds.loc);
                if (ds.at.aligned > ds.align) {
                    x->fa[base + nf] = ds.at.aligned;
                } else {
                    x->fa[base + nf] = ds.align;
                }
                x->fp[base + nf] = ds.at.packed;
                x->n = base + ++nf;
            }
            cc::next(c);
            continue;
        }
        for (;;) {
            cc::Declarator d;
            uint32_t first = 0, nops = 0;
            cc::AstQualifiedType t = ds.ty;
            cc::Field f = {.name = 0};

            if (!cc::token_is(c, lex::LexTokenColon)) {
                cc::declarator_parse(c, &d, false, &first, &nops);
                t = cc::declarator_apply(c, ds.ty, first, nops);
                c->ndops = first;
            } else {
                memset(&d, 0, sizeof(d));
                d.loc = cc::tok(c)->loc;
            }
            f.name = d.name;
            f.loc = d.loc;
            if (cc::token_accept(c, lex::LexTokenColon)) {
                I128 w = 0;
                uint32_t wn = 0;
                uint64_t bits = AST_TYPE_KIND(c, t) == cc::AstTypeBool
                                    ? 1
                                    : cc::type_integer_bits(c, t);
                pp::DiagSpan wr;

                cc::constant_expression_parse(c, &w, &wn);
                wr = wn ? cc::node_range(c, wn)
                        : VCC_LITERAL(pp::DiagSpan, d.loc, d.loc);
                if (!cc::type_complete(c, t))
                    ; /* clang: only "field has incomplete type", below */
                else if (!cc::type_is_integer(c, t))
                    cc::report(c, "error", d.loc, &wr, 1, nullptr, 0,
                               "bit-field '%.*s' has non-integral type '%s'",
                               CC_IDENTIFIER(d.name), cc::tyname(c, t));
                if (!cc::type_complete(c, t))
                    w = 0;
                else if (w < 0)
                    cc::report_error(
                        c, d.loc, "bit-field '%.*s' has negative width (%lld)",
                        CC_IDENTIFIER(d.name), static_cast<long long>(w)),
                        w = 0;
                else if (static_cast<uint64_t>(w) > bits) {
                    if (bits == 1)
                        cc::report_error(
                            c, d.loc,
                            "width of bit-field '%.*s' (%lld bits) "
                            "exceeds the width of its type (1 bit)",
                            CC_IDENTIFIER(d.name), static_cast<long long>(w));
                    else
                        cc::report_error(
                            c, d.loc,
                            "width of bit-field '%.*s' (%lld bits) exceeds the "
                            "width of its type (%llu bits)",
                            CC_IDENTIFIER(d.name), static_cast<long long>(w),
                            static_cast<unsigned long long>(bits));
                    w = 0;
                } else if (w == 0 && d.name)
                    cc::report(c, "error", d.loc, &wr, 1, nullptr, 0,
                               "named bit-field '%.*s' has zero width",
                               CC_IDENTIFIER(d.name));
                f.bitfield = 1;
                f.width = static_cast<uint16_t>(w);
            }
            cc::attribute_list_parse(c, &d.at);
            cc::attribute_merge(&d.at, &ds.at);
            if (d.at.mode) {
                int k = cc::attribute_mode_kind(c, d.at.mode,
                                                cc::type_is_signed(c, t));

                if (k)
                    t = cc::type_basic(k);
            }
            if (d.at.vecsize)
                t = cc::declarator_vector_attribute_apply(c, t, d.at.vecsize,
                                                          d.loc);
            f.ty = t;
            f.tdef = cc::typedef_sugar_declared(c, ds.tdef, ds.ty, t);
            f.counted_by = d.at.counted_by;
            f.depr = d.at.depr ? cc::attribute_new(c, &d.at) : 0;
            if (cc::type_is_function(c, t))
                cc::report_error(c, d.loc,
                                 "field '%.*s' declared as a function",
                                 CC_IDENTIFIER(d.name));
            else if (AST_TYPE_KIND(c, t) == cc::AstTypeSveBuiltin) {
                cc::report_error(c, d.loc, "field has sizeless type '%s'",
                                 cc::tyname(c, t));
                f.invalid = 1;
            } else if (!ds.invalid && !cc::type_complete(c, t) &&
                       !(cc::type_is_array(c, t) &&
                         (AST_TYPE(c, t)->flags & cc::AstTypeFlagIncomplete))) {
                cc::report_error(c, d.loc, "field has incomplete type '%s'",
                                 cc::tyname(c, t));
                cc::report_forward_note(c, t);
                f.invalid = 1;
                /* a record that contains itself would send initializers
                 * into infinite brace elision */
                f.ty = cc::type_basic(cc::AstTypeInt);
            }
            if (ds.invalid)
                f.invalid = 1;
            if (nf >= (1u << 20))
                cc::report_fatal(c, d.loc, "too many members");
            for (uint32_t i = 0; f.name && i < nf; i++)
                if (x->fs[base + i].name == f.name) {
                    cc::report_error(c, d.loc, "duplicate member '%.*s'",
                                     CC_IDENTIFIER(f.name));
                    cc::report_note(c, x->fs[base + i].loc,
                                    "previous declaration is here");
                    break;
                }
            if (base + nf >= x->cap)
                cc::record_scratch_grow(x, base + nf + 1);
            if (d.at.aligned > ds.align) {
                x->fa[base + nf] = d.at.aligned;
            } else {
                x->fa[base + nf] = ds.align;
            }
            x->fp[base + nf] = d.at.packed;
            x->fs[base + nf] = f;
            x->n = base + ++nf;
            if (!cc::token_accept(c, lex::LexTokenComma))
                break;
        }
        if (!cc::token_accept(c, lex::LexTokenSemicolon)) [[unlikely]]
            cc::record_member_semicolon_expect(c);
    }
    CC_RECOVERY_POP(c, &rv);
    cc::next(c);
    c->in_struct--;
    cc::attribute_list_parse(c, &post);
    r = &c->types.tags[ti];
    r->f = static_cast<cc::Field *>(
        cc::heap_allocate(c, (nf + 1) * sizeof(cc::Field)));
    memcpy(r->f, &x->fs[base], nf * sizeof(cc::Field));
    fs = r->f;
    r->nfield = nf;
    cc::tag_deprecate(c, ti, &post);
    r = &c->types.tags[ti];
    if (post.ms_struct)
        r->flags |= cc::AstRecordFlagMsStruct;
    if (post.gcc_struct)
        r->flags |= cc::AstRecordFlagGccStruct;
    if (post.packed)
        r->flags |= cc::AstRecordFlagPacked;
    common::keep_max(r->maxalign, post.aligned);
    if (post.transparent)
        c->types.ty[r->ty].flags |= cc::AstTypeFlagTransparent;
    for (uint32_t i = 0; i < nf; i++)
        if (cc::type_is_array(c, fs[i].ty) &&
            (AST_TYPE(c, fs[i].ty)->flags & cc::AstTypeFlagIncomplete)) {
            if (!(r->flags & cc::AstRecordFlagUnion) && i + 1 < nf) {
                cc::report_error(c, fs[i].loc,
                                 "flexible array member '%.*s' with type '%s' "
                                 "is not at the end of struct",
                                 CC_IDENTIFIER(fs[i].name),
                                 cc::tyname(c, fs[i].ty));
                cc::report_note(c, fs[i + 1].loc,
                                "next field declaration is here");
            }
            r->flags |= cc::AstRecordFlagFlexible;
        }
    cc::layout_record(c, r, &x->fa[base], &x->fp[base]);
    r->flags = (r->flags | cc::AstRecordFlagComplete) &
               ~static_cast<uint32_t>(cc::AstRecordFlagBeingDefined);
    x->n = base;
}

CC_PRIVATE void enum_body_parse(cc::Context *c, uint32_t ti, Attrs *after,
                                uint32_t loc)
{
    I128 v = -1, mn = 0, mx = 0;
    bool any = false;
    cc::IdList cs;
    cc::AstQualifiedType fixed = 0;

    CC_REPLAY_TAG_WRITE_LOG(c, ti);
    cc::id_list_init(&cs);
    if (cc::token_accept(c, lex::LexTokenColon)) {
        cc::DeclarationSpecifiers ds;
        uint32_t baseloc = cc::tok(c)->loc, colon = c->prevloc;
        cc::Tag *r = &c->types.tags[ti];
        cc::AstQualifiedType old = c->types.ty[r->ty].base;

        if (!cc::declaration_specifiers_parse(c, &ds, false))
            cc::report_fatal(c, baseloc, "expected an integer underlying type");
        fixed = ds.ty;
        if (AST_TYPE(c, fixed)->flags & cc::AstTypeFlagAtomic) {
            cc::report_error(
                c, baseloc,
                "atomic enumeration underlying type is not supported");
            fixed = AST_QUALIFIED_TYPE(AST_TYPE(c, fixed)->n,
                                       AST_QUALIFIED_TYPE_QUALIFIERS(fixed));
        }
        if (!cc::type_is_integer(c, fixed) ||
            AST_TYPE_KIND(c, fixed) == cc::AstTypeEnum ||
            (cc::type_kind_is_integer(AST_TYPE_KIND(c, fixed)) &&
             AST_TYPE(c, fixed)->n)) {
            cc::report_error(c, baseloc, "'%s' is an invalid underlying type",
                             cc::tyname(c, fixed));
            fixed = cc::type_basic(cc::AstTypeInt);
        }
        if (AST_QUALIFIED_TYPE_QUALIFIERS(fixed))
            cc::report_warning(
                c, "ignored-qualifiers", true, nullptr, baseloc, nullptr, 0,
                nullptr, 0,
                "qualifiers in enumeration underlying type are ignored");
        fixed = AST_QUALIFIED_TYPE_UNQUALIFIED(fixed);
        if ((r->flags & cc::AstRecordFlagEnumDeclared) &&
            !(r->flags & cc::AstRecordFlagEnumFixed)) {
            cc::report_error(c, loc,
                             "enumeration previously declared with nonfixed "
                             "underlying type");
            cc::report_note(c, r->loc, "previous declaration is here");
        } else if ((r->flags & cc::AstRecordFlagEnumFixed) &&
                   !cc::type_is_compatible(c, fixed, old)) {
            cc::report_error(c, loc,
                             "enumeration redeclared with different underlying "
                             "type '%s' (was '%s')",
                             cc::tyname(c, fixed), cc::tyname(c, old));
            cc::report_note(c, r->loc, "previous declaration is here");
        }
        r->flags |= cc::AstRecordFlagEnumFixed | cc::AstRecordFlagComplete;
        c->types.ty[r->ty].base = fixed;
        c->types.ty[r->ty].size = r->size = cc::type_size(c, fixed);
        c->types.ty[r->ty].align = r->align = cc::type_alignment(c, fixed);
        if (c->o->std != 23)
            CC_REPORT_EXTENSION(c, "c23-extensions", cc::warning_group_pedantic,
                                loc,
                                "enumeration types with a fixed underlying "
                                "type are a C23 extension");
        else {
            static const auto compat_groups = std::to_array<const char *const>(
                {"pre-c23-compat-pedantic", nullptr});
            cc::report_warning(c, "pre-c23-compat", false, compat_groups.data(),
                               loc, nullptr, 0, nullptr, 0,
                               "enumeration types with a fixed underlying type "
                               "are incompatible with C standards before C23");
        }
        if (!cc::token_is(c, lex::LexTokenLeftBrace)) {
            if (!cc::token_is(c, lex::LexTokenSemicolon))
                cc::report_error(c, colon,
                                 "non-defining declaration of enumeration with "
                                 "a fixed underlying type must be standalone "
                                 "[-Welaborated-enum-base]");
            return;
        }
    } else if (c->types.tags[ti].flags & cc::AstRecordFlagEnumFixed) {
        cc::report_error(
            c, loc,
            "enumeration previously declared with fixed underlying type");
        cc::report_note(c, c->types.tags[ti].loc,
                        "previous declaration is here");
        fixed = c->types.ty[c->types.tags[ti].ty].base;
    }
    if (c->types.tags[ti].flags & cc::AstRecordFlagEnumDefined) {
        cc::report_error(c, loc, "redefinition of enumeration");
        cc::report_note(c, c->types.tags[ti].loc,
                        "previous definition is here");
    }
    cc::token_expect(c, lex::LexTokenLeftBrace, "'{'");
    c->types.tags[ti].flags |= cc::AstRecordFlagBeingDefined;
    while (!cc::token_is(c, lex::LexTokenRightBrace)) {
        uint32_t name = 0, loc2 = 0, s = 0;
        Attrs ea = {};

        if (!cc::token_is(c, lex::LexTokenIdentifier) ||
            cc::token_keyword(cc::tok(c)))
            cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
        name = cc::tok(c)->id;
        loc2 = cc::tok(c)->loc;
        cc::next(c);
        cc::attribute_list_parse(c, &ea);
        bool explicit_value = cc::token_accept(c, lex::LexTokenEqual);
        if (explicit_value)
            cc::constant_expression_parse(c, &v, nullptr);
        else
            v++;
        if (fixed) {
            unsigned bits =
                AST_TYPE_KIND(c, fixed) == cc::AstTypeBool
                    ? 1
                    : static_cast<unsigned>(cc::type_size(c, fixed)) * 8;
            bool sign = cc::type_is_signed(c, fixed);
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
                    cc::report_error(c, loc2,
                                     "enumerator value is not representable in "
                                     "underlying type '%s'",
                                     cc::tyname(c, fixed));
                else {
                    std::array<char, 48> b;
                    cc::format_i128(b.data(), sizeof b, v);
                    cc::report_error(c, loc2,
                                     "enumerator value %s is not representable "
                                     "in underlying type '%s'",
                                     b.data(), cc::tyname(c, fixed));
                }
            }
        }
        if (!any || v < mn)
            mn = v;
        if (!any || v > mx)
            mx = v;
        any = true;
        {
            uint32_t o = cc::symbol_lookup(c, name);

            if (o && c->syms[o].depth == c->depth &&
                c->syms[o].kind != cc::CcSymbolNamespaceTag) {
                if (c->syms[o].kind == cc::AstSymbolEnumerator)
                    cc::report_error(c, loc2,
                                     "redefinition of enumerator '%.*s'",
                                     CC_IDENTIFIER(name));
                else
                    cc::report_error(
                        c, loc2,
                        "redefinition of '%.*s' as different kind of symbol",
                        CC_IDENTIFIER(name));
                cc::report_note(c, c->syms[o].loc,
                                "previous definition is here");
            }
        }
        if (!fixed && (v < INT32_MIN || v > INT32_MAX) && c->o->std != 23)
            [[unlikely]] {
            std::array<char, 48> b;

            cc::format_i128(b.data(), sizeof b, v);
            CC_REPORT_EXTENSION(c, "c23-extensions", cc::warning_group_pedantic,
                                loc2,
                                "enumerator value which exceeds the range of "
                                "'int' is a C23 extension "
                                "(%s is too %s)",
                                b.data(), v < 0 ? "small" : "large");
        }
        s = cc::symbol_new(
            c, cc::AstSymbolEnumerator, name,
            fixed ? AST_QUALIFIED_TYPE(c->types.tags[ti].ty, 0)
            : v >= INT32_MIN && v <= INT32_MAX ? cc::type_basic(cc::AstTypeInt)
            : v >= 0 && v <= UINT32_MAX ? cc::type_basic(cc::AstTypeUnsignedInt)
            : v >= INT64_MIN && v <= INT64_MAX
                ? cc::type_basic(CC_I64(c, false))
                : cc::type_basic(CC_I64(c, true)),
            loc2);
        if (ea.depr) [[unlikely]]
            cc::attribute_apply_symbol(c, &c->syms[s], &ea);
        c->syms[s].val = static_cast<int64_t>(v);
        cc::symbol_bind(c, s);
        cc::scope_prototype_bindings_save(c, s);
        cc::id_list_append(c, &cs, s);
        if (!cc::token_accept(c, lex::LexTokenComma))
            break;
    }
    cc::token_expect(c, lex::LexTokenRightBrace, "'}'");
    cc::attribute_list_parse(c, after);
    {
        cc::AstQualifiedType best = 0;
        cc::Ctype *et = &c->types.ty[c->types.tags[ti].ty];

        if (fixed) {
            best = AST_QUALIFIED_TYPE_UNQUALIFIED(fixed);
        } else if (after->packed) {
            if (mn < 0) {
                if (mn >= INT8_MIN && mx <= INT8_MAX) {
                    best = cc::type_basic(cc::AstTypeSignedChar);
                } else if (mn >= INT16_MIN && mx <= INT16_MAX) {
                    best = cc::type_basic(cc::AstTypeShort);
                } else if (mn >= INT32_MIN && mx <= INT32_MAX) {
                    best = cc::type_basic(cc::AstTypeInt);
                } else {
                    best = cc::type_basic(CC_I64(c, false));
                }
            } else {
                if (mx <= UINT8_MAX) {
                    best = cc::type_basic(cc::AstTypeUnsignedChar);
                } else if (mx <= UINT16_MAX) {
                    best = cc::type_basic(cc::AstTypeUnsignedShort);
                } else if (mx <= UINT32_MAX) {
                    best = cc::type_basic(cc::AstTypeUnsignedInt);
                } else {
                    best = cc::type_basic(CC_I64(c, true));
                }
            }
        } else if (mn < 0) {
            if (mn >= INT32_MIN && mx <= INT32_MAX) {
                best = cc::type_basic(cc::AstTypeInt);
            } else {
                best = cc::type_basic(CC_I64(c, false));
            }
        } else {
            if (mx <= UINT32_MAX) {
                best = cc::type_basic(cc::AstTypeUnsignedInt);
            } else {
                best = cc::type_basic(CC_I64(c, true));
            }
        }
        et->base = best;
        et->size = cc::type_size(c, best);
        et->align = cc::type_alignment(c, best);
        c->types.tags[ti].flags =
            (c->types.tags[ti].flags | cc::AstRecordFlagComplete |
             cc::AstRecordFlagEnumDefined) &
            ~static_cast<uint32_t>(cc::AstRecordFlagBeingDefined);
        c->types.tags[ti].size = et->size;
        c->types.tags[ti].align = et->align;
        /* clang: if every value fits int the enumerators are int, else all of
		 * them have the enumerated type */
        for (auto entry : cs) {
            cc::Sym *y = &c->syms[entry];

            if (fixed || mn < INT32_MIN || mx > INT32_MAX)
                y->ty = AST_QUALIFIED_TYPE(c->types.tags[ti].ty, 0);
            else
                y->ty = cc::type_basic(cc::AstTypeInt);
        }
        c->types.tags[ti].enums = cc::id_list_freeze(c, &cs);
        c->types.tags[ti].nenum = cs.n;
    }
}

} // namespace cc
