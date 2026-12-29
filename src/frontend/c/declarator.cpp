/* vcc front end: declarators */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

enum {
    CcDeclaratorQualifierAtomic = 8
}; /* dop.q: _Atomic on a pointer (beside Q_*) */

/* ---------------- declarators ---------------- */

/* GNU vector_size modifies the scalar leaf, retaining declarator layers. */
cc::AstQualifiedType declarator_vector_attribute_apply(cc::Context *c,
                                                       cc::AstQualifiedType t,
                                                       uint32_t size,
                                                       uint32_t loc)
{
    int kind = cc::type_kind(c, t);
    if (kind == cc::AstTypePointer || kind == cc::AstTypeArray ||
        kind == cc::AstTypeFunction) {
        cc::Ctype outer = *cc::type_at(c, t);
        outer.base =
            cc::declarator_vector_attribute_apply(c, outer.base, size, loc);
        if (kind == cc::AstTypeArray) {
            outer.align = cc::type_alignment(c, outer.base);
            if (!(outer.flags &
                  (cc::AstTypeFlagVla | cc::AstTypeFlagIncomplete)))
                outer.size = cc::type_size(c, outer.base) * outer.n;
        }
        return cc::ast_qualified_type(cc::type_intern(c, &outer),
                                      cc::ast_type_qualifiers(t));
    }
    if (cc::type_is_bitint(c, t)) {
        cc::report_error(
            c, loc,
            "vector integer elements wider than 128 bits are not supported");
        return t;
    }
    if (kind == cc::AstTypeBool || !cc::type_is_arithmetic(c, t) ||
        cc::type_is_complex(c, t) || !cc::type_size(c, t) ||
        !vector_size_fits(size, cc::type_size(c, t))) {
        cc::report_error(c, loc, "invalid vector element type '%s'",
                         cc::tyname(c, t));
        return t;
    }
    /* (the element's qualifiers are not the vector's: clang assigns to a vector of const short, and libc++'s
	   __simd_vector<const char16_t, N> is one) */
    return cc::ast_qualified_type(
        cc::ast_type_index(cc::type_vector(c, t, size)), 0);
}

/* false when the list did not end in its ')' (the declaration is invalid, clang) */
static bool declarator_parameter_list_parse(cc::Context *c,
                                            cc::DeclaratorOperation *op,
                                            const Attrs *leading)
{
    cc::IdList ptys, psyms;
    int fl = 0;
    uint32_t
        open = c->previous.loc,
        voidat =
            0; /* the '('; a 'void' that is not alone (clang: after the list) */

    uint32_t prefer = 0;

    cc::id_list_init(c, &ptys);
    cc::id_list_init(c, &psyms);
    cc::scope_open(c);
    op->kr = false;
    if (!c->in_proto)
        c->prototype_tags.clear();
    if (cc::token_is(c, lex::LexTokenRightParen)) {
        if (cc::keyword_map != cc::keyword_map_c23)
            fl |= cc::AstTypeFlagNoPrototype;
    } else if (cc::token_is_keyword(c, cc::KW_void) &&
               cc::token_peek(c, 1)->kind == lex::LexTokenRightParen) {
        cc::next(c);
    } else if (cc::token_is(c, lex::LexTokenIdentifier) &&
               !cc::token_keyword(cc::tok(c)) &&
               !cc::token_is_typedef_name(c, cc::tok(c)) &&
               (cc::token_peek(c, 1)->kind == lex::LexTokenComma ||
                cc::token_peek(c, 1)->kind == lex::LexTokenRightParen)) {
        /* K&R identifier list: int for now, the declarations before the body set the types */
        fl |= cc::AstTypeFlagNoPrototype;
        op->kr = true;
        for (;;) {
            uint32_t s = 0;

            if (!cc::token_is(c, lex::LexTokenIdentifier) ||
                cc::token_keyword(cc::tok(c)))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            s = cc::symbol_new(c, cc::AstSymbolVariable, cc::tok(c)->id,
                               cc::type_basic(cc::AstTypeInt), cc::tok(c)->loc);
            c->syms[s].flags |= cc::AstSymbolFlagParameter;
            c->syms[s].sc = cc::AstStorageAuto;
            cc::id_list_append(&psyms, s);
            cc::next(c);
            if (!cc::token_accept(c, lex::LexTokenComma))
                break;
        }
    } else {
        if (!c->in_proto)
            c->prototype_tags.clear();
        c->in_proto++;
        for (;;) {
            cc::DeclarationSpecifiers ds{};
            cc::Declarator d{};
            uint32_t first = 0, nops = 0, s = 0;
            cc::AstQualifiedType t = 0;

            if (cc::token_accept(c, lex::LexTokenEllipsis)) {
                fl |= cc::AstTypeFlagVariadic;
                break;
            }
            if (!cc::declaration_specifiers_parse(c, &ds, true)) {
                /* clang: an implicit-int parameter is only an error outside system headers */
                if (cc::token_is(c, lex::LexTokenIdentifier) &&
                    !cc::token_keyword(cc::tok(c)) &&
                    pp::location_is_in_system_header(c->p, cc::tok(c)->loc)) {
                    memset(&ds, 0, sizeof(ds));
                    ds.ty = cc::type_basic(cc::AstTypeInt);
                    ds.loc = cc::tok(c)->loc;
                } else if (cc::token_is(c, lex::LexTokenIdentifier)) {
                    cc::declaration_specifiers_unknown_type_report(c, &ds,
                                                                   true);
                } else {
                    cc::report_fatal(c, cc::tok(c)->loc,
                                     "expected parameter declarator");
                }
            }
            if (leading && ptys.empty()) {
                cc::attribute_merge(&ds.at, leading);
                if (leading->mode) {
                    int kind = cc::attribute_mode_kind(
                        c, leading->mode, cc::type_is_signed(c, ds.ty));
                    if (kind)
                        ds.ty = cc::type_basic(kind);
                }
            }
            if (ds.constexpr_)
                cc::report_error(c, ds.loc,
                                 "function parameter cannot be constexpr");
            cc::declarator_parse(c, &d, true, &first, &nops);
            if (!d.name && !d.loc)
                d.loc =
                    cc::tok(c)
                        ->loc; /* an unnamed parameter: where its name would be (clang) */
            cc::attribute_list_parse(c, &d.at);
            prefer += d.at.enable_if + ds.at.enable_if;
            t = cc::declarator_apply(c, ds.ty, first, nops);
            c->ndops = first;
            {
                /* int __attribute__((vector_size(16))) p: a vector parameter, as a declaration */
                uint32_t vs = 0;
                if (d.at.vecsize) {
                    vs = d.at.vecsize;
                } else {
                    vs = ds.at.vecsize;
                }

                if (vs)
                    t = cc::declarator_vector_attribute_apply(c, t, vs, d.loc);
            }
            {
                /* ms_abi int (*f)(int): on the function type through the pointer, as declare() */
                uint32_t fa = 0;
                if (d.at.fnabi) {
                    fa = d.at.fnabi;
                } else {
                    fa = ds.at.fnabi;
                }

                if (fa) [[unlikely]] {
                    int conv = 0;
                    if (fa == (cc::target_is_windows(c) ? cc::CcFnabiMs
                                                        : cc::CcFnabiSysv)) {
                        conv = cc::CcFnabiDefault;
                    } else {
                        conv = static_cast<int>(fa);
                    }
                    cc::AstQualifiedType ft = cc::ty_fnabi(c, t, conv);

                    if (ft)
                        t = ft;
                }
            }
            /* adjustments (C11 6.7.6.3p7-8) */
            uint32_t vsize = 0;

            int pk = cc::type_kind(c, t);

            if (pk == cc::AstTypeArray) {
                const cc::DeclaratorOperation *ad = nullptr;
                if (nops) {
                    ad = &c->dops[first + nops - 1];
                } else {
                    ad = nullptr;
                }
                int q = 0;
                if (ad && ad->kind == 1) {
                    q = static_cast<int>(ad->q);
                } else {
                    q = 0;
                }

                /* int a[n++]: the size is still evaluated on entry (cc_function_definition_parse) */
                if ((cc::type_at(c, t)->flags & cc::AstTypeFlagVla) &&
                    cc::type_at(c, t)->n &&
                    cc::expression_has_side_effects(c, cc::type_at(c, t)->n))
                    vsize = cc::type_at(c, t)->n;
                t = cc::ast_qualified_type(cc::ast_type_index(cc::type_pointer(
                                               c, cc::type_at(c, t)->base)),
                                           q);
            } else if (pk == cc::AstTypeFunction) {
                t = cc::type_pointer(c, t);
            } else if (pk == cc::AstTypeVoid) [[unlikely]] {
                if (!d.name && ptys.empty() &&
                    !cc::token_is(c, lex::LexTokenComma) &&
                    !cc::ast_type_qualifiers(t))
                    break; /* "(void void)" after its error, "(void;": still no parameters */
                /* "(int a, void)", "(void x)": clang's errors (where the name would be);
				   the parameter is invalid */
                if (d.name)
                    cc::report_error(c, d.loc,
                                     "argument may not have 'void' type");
                else if (!voidat)
                    voidat = cc::tok(c)->loc;
                ds.invalid = true;
            }
            cc::id_list_append(&ptys, t);
            if (d.name) {
                uint32_t o = cc::symbol_lookup(c, d.name);

                if (o && c->syms[o].depth == c->depth &&
                    (c->syms[o].flags & cc::AstSymbolFlagParameter)) {
                    cc::report_error(c, d.loc,
                                     "redefinition of parameter '%.*s'",
                                     cc::identifier_length(d.name),
                                     cc::identifier_string(d.name));
                    cc::report_note(c, c->syms[o].loc,
                                    "previous declaration is here");
                    d.name = 0; /* clang: the parameter loses its name */
                }
            }
            uint32_t selected = 0;
            if (d.loc) {
                selected = d.loc;
            } else {
                selected = ds.loc;
            }
            s = cc::symbol_new(c, cc::AstSymbolVariable, d.name, t, selected);
            c->syms[s].tdef = cc::typedef_sugar_declared(c, ds.tdef, ds.ty, t);
            c->syms[s].flags |=
                cc::AstSymbolFlagParameter |
                ((d.at.nonnull | ds.at.nonnull)
                     ? static_cast<uint32_t>(cc::AstSymbolFlagNonnull)
                     : 0) |
                (ds.invalid ? static_cast<uint32_t>(cc::AstSymbolFlagInvalid)
                            : 0);
            if (ds.invalid) [[unlikely]]
                cc::report_delayed_bug(c, d.loc,
                                       "an invalid parameter without an error");
            c->syms[s].body =
                vsize; /* parameters: a decayed VLA's size expression with side effects */
            if (ds.sc == cc::AstStorageRegister) {
                c->syms[s].sc = cc::AstStorageRegister;
            } else {
                c->syms[s].sc = cc::AstStorageAuto;
            }
            cc::symbol_bind(c, s);
            cc::id_list_append(&psyms, s);
            if (!cc::token_accept(c, lex::LexTokenComma))
                break;
        }
        c->in_proto--;
    }
    if (voidat) [[unlikely]] /* the list parsed: "(int, void)", "(void, int)" */
        cc::report_error(
            c, voidat,
            "'void' must be the first and only parameter if specified");
    cc::scope_close_prototype(c);
    c->param_prefer = prefer;
    bool ok = cc::token_is(c, lex::LexTokenRightParen);

    cc::token_expect_match(c, lex::LexTokenRightParen, open);
    op->kind = 2;
    op->fl = static_cast<uint16_t>(fl);
    op->a = cc::id_list_freeze(c, &ptys);
    op->b = ptys.size();
    op->np = psyms.size();
    /* the parameter syms follow the types */
    cc::id_list_freeze(c, &psyms);
    return ok;
}
/* the digits of n in groups of three, as clang writes a count: 1'099'511'627'776 */
static const char *grouped_digits(U128 n, std::array<char, 64> *text)
{
    size_t at = text->size() - 1;
    int digits = 0;

    (*text)[at] = 0;
    do {
        if (digits && digits % 3 == 0)
            (*text)[--at] = '\'';
        (*text)[--at] = static_cast<char>('0' + n % 10);
        digits++;
        n /= 10;
    } while (n);
    return text->data() + at;
}

static void declarator_array_suffix_parse(cc::Context *c,
                                          cc::DeclaratorOperation *op,
                                          uint32_t name)
{
    int q = 0;

    op->kind = 1;
    op->loc = c->previous.loc;
    op->fl = 0;
    for (;;) {
        int kw = cc::token_keyword(cc::tok(c));

        if (kw == cc::KW_static) {
            cc::next(c);
        } else if (kw == cc::KW_const || kw == cc::KW___const ||
                   kw == cc::KW___const__) {
            q |= cc::AstQualifierConst, cc::next(c);
        } else if (kw == cc::KW_volatile || kw == cc::KW___volatile__ ||
                   kw == cc::KW___volatile) {
            q |= cc::AstQualifierVolatile, cc::next(c);
        } else if (kw == cc::KW_restrict || kw == cc::KW___restrict ||
                   kw == cc::KW___restrict__) {
            q |= cc::AstQualifierRestrict, cc::next(c);
        } else if (cc::token_is_nullability(c, cc::tok(c))) {
            cc::next(c);
        } else {
            break;
        }
    }
    op->q = static_cast<uint8_t>(q);
    op->np =
        cc::tok(c)
            ->loc; /* where the size is written (an array of VLAs: its size node) */
    if (cc::token_accept(c, lex::LexTokenRightSquare)) {
        op->fl = cc::AstTypeFlagIncomplete;
        return;
    }
    if (cc::token_is(c, lex::LexTokenStar) &&
        cc::token_peek(c, 1)->kind == lex::LexTokenRightSquare) {
        cc::next(c), cc::next(c);
        op->fl = cc::AstTypeFlagVla;
        op->a = 0;
        return;
    }
    {
        uint32_t n = cc::node_rvalue(c, cc::assignment_parse(c));
        I128 v = 0;
        cc::Value bound{};

        cc::token_expect(c, lex::LexTokenRightSquare, "']'");
        if (!cc::type_is_integer(c, cc::node_at(c, n)->ty)) {
            diag::Span r = cc::node_range(c, n);

            cc::report(c, "error", cc::node_at(c, n)->loc, &r, 1, nullptr, 0,
                       "size of array has non-integer type '%s'",
                       cc::tyname(c, cc::node_at(c, n)->ty));
            v = 1;
        } else if (!cc::constant_eval(c, n, &bound) ||
                   bound.kind != cc::CcValueInteger ||
                   (!bound.ice && cc::expression_has_side_effects(c, n))) {
            /* Knowing the value of (callback(), 1) does not make its
			   evaluation optional. Keep effectful bounds in the VLA type.
			   An ICE may contain unevaluated calls in a short-circuit arm. */
            op->fl = cc::AstTypeFlagVla;
            op->a = n;
            return;
        } else {
            v = bound.i;
        }
        bool negative = v < 0 && cc::type_is_signed(c, cc::node_at(c, n)->ty);
        if (!negative && static_cast<U128>(v) >> 64) {
            std::array<char, 64> text{};

            cc::report_error(c, op->np, "array is too large (%s elements)",
                             cc::grouped_digits(static_cast<U128>(v), &text));
            v = 1;
        }
        if (negative) {
            diag::Span r = cc::node_range(c, n);

            if (name)
                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "'%.*s' declared as an array with a negative size",
                           cc::identifier_length(name),
                           cc::identifier_string(name));
            else
                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "array size is negative");
            v = 1;
        }
        if (v == 0) [[unlikely]]
            cc::report_extension(c, "zero-length-array", cc::warning_group_gnu,
                                 cc::node_range(c, n).b,
                                 "zero size arrays are an extension");
        op->a = static_cast<uint32_t>(static_cast<uint64_t>(v));
        op->b = static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32);
    }
}

static bool declarator_nested_parse(cc::Context *c, bool abstract_ok)
{
    const pp::Ptok *t = cc::token_peek(c, 1);
    int kw = cc::token_keyword(t);

    if (t->kind == lex::LexTokenStar || t->kind == lex::LexTokenCaret)
        return true;
    if (t->kind == lex::LexTokenLeftParen)
        return true; /* "((": only a nested declarator (an abstract one or a named one) */
    if (t->kind == lex::LexTokenLeftSquare)
        return abstract_ok;
    if (kw == cc::KW___attribute__ || kw == cc::KW___attribute)
        return true;
    if (t->kind == lex::LexTokenIdentifier && !kw &&
        !cc::token_is_typedef_name(c, t))
        return true;
    return false;
}

/*
 * Parse a declarator into the op stack; ops [*first, *first + *nops) in the
 * order they apply to the base type (pointers, suffixes right to left, then
 * the nested declarator's ops).
 */
/* Arena-backed growth keeps flat declarators off the C stack. Recovery resets
 * ndops; temporary buffers are reclaimed with the translation unit arena. */
static cc::DeclaratorOperation *
declarator_operations_grow(cc::Context *c, cc::DeclaratorOperation *old,
                           uint32_t used, uint32_t *cap, uint32_t need)
{
    uint32_t nc = *cap;
    cc::DeclaratorOperation *p = nullptr;

    if (need > CC_DECLARATOR_OPERATIONS_MAX)
        cc::report_fatal(c, cc::tok(c)->loc, "declarator too complex");
    while (nc < need)
        nc *= 2;
    p = static_cast<cc::DeclaratorOperation *>(
        cc::heap_allocate(c, nc * sizeof(*p)));
    memcpy(p, old, used * sizeof(*p));
    *cap = nc;
    return p;
}

void declarator_parse(cc::Context *c, cc::Declarator *d, bool abstract_ok,
                      uint32_t *first, uint32_t *nops)
{
    cc::DeclaratorOperation ptrbuf[16], sufbuf[8], *ptrs = ptrbuf,
                                                   *sufs = sufbuf;
    uint32_t pcap = 16, scap = 8;
    int np = 0, ns = 0;
    uint32_t ifirst = 0, inops = 0;
    bool inner = false;
    cc::Declarator id{};

    if (port::stack_guard_low()) /* int (((((... nests declarators */
        cc::report_fatal(c, cc::tok(c)->loc, "declarator nested too deeply");

    memset(d, 0, sizeof(*d));
    d->loc = cc::tok(c)->loc;
    for (;;) {
        if (cc::token_is(c, lex::LexTokenStar) ||
            cc::token_is(
                c,
                lex::
                    LexTokenCaret)) { /* ^: a block pointer (Darwin SDK prototypes) */
            int q = 0, blk = cc::token_is(c, lex::LexTokenCaret);

            cc::next(c);

            for (;;) {
                int kw = cc::token_keyword(cc::tok(c));

                if (kw == cc::KW_const || kw == cc::KW___const ||
                    kw == cc::KW___const__)
                    q |= cc::AstQualifierConst;
                else if (kw == cc::KW_volatile || kw == cc::KW___volatile__ ||
                         kw == cc::KW___volatile)
                    q |= cc::AstQualifierVolatile;
                else if (kw == cc::KW_restrict || kw == cc::KW___restrict ||
                         kw == cc::KW___restrict__)
                    q |= cc::AstQualifierRestrict;
                else if (kw == cc::KW__Atomic)
                    q |= cc::CcDeclaratorQualifierAtomic;
                else if (cc::token_is_nullability(c, cc::tok(c)))
                    ;
                else if (kw == cc::KW___attribute__ ||
                         kw == cc::KW___attribute ||
                         (cc::token_is(c, lex::LexTokenLeftSquare) &&
                          cc::token_peek(c, 1)->kind ==
                              lex::LexTokenLeftSquare)) {
                    cc::attribute_list_parse(c, &d->at);
                    continue;
                } else
                    break;
                cc::next(c);
            }
            if (static_cast<uint32_t>(np) == pcap)
                ptrs = cc::declarator_operations_grow(
                    c, ptrs, static_cast<uint32_t>(np), &pcap, pcap + 1);
            ptrs[np++] =
                VCC_LITERAL(cc::DeclaratorOperation, .kind = 0, .q = (uint8_t)q,
                            .fl = (uint16_t)(blk ? cc::AstTypeFlagBlock : 0));
            continue;
        }
        if (cc::token_is_keyword(c, cc::KW___attribute__) ||
            cc::token_is_keyword(c, cc::KW___attribute)) {
            cc::attribute_list_parse(c, &d->at);
            continue;
        }
        break;
    }
    if (cc::token_is(c, lex::LexTokenLeftParen) &&
        cc::declarator_nested_parse(c, abstract_ok)) {
        uint32_t plb0 = cc::tok(c)->loc;

        cc::next(c);
        cc::attribute_list_parse(c, &d->at);
        if (abstract_ok && cc::token_is_declaration_start(c, cc::tok(c))) {
            /* (attributes type ...) starts an abstract function parameter
			   list, while (attributes *name) still groups a declarator. */
            Attrs leading = d->at;
            memset(&d->at, 0, sizeof d->at);
            if (!cc::declarator_parameter_list_parse(c, &sufs[ns], &leading))
                d->invalid = true;
            d->psyms = sufs[ns].a + sufs[ns].b;
            d->npsyms = sufs[ns].np;
            d->kr = sufs[ns].kr, d->has_func = true;
            d->plb = plb0, d->ple = c->previous.loc;
            ns++;
        } else {
            cc::declarator_parse(c, &id, abstract_ok, &ifirst, &inops);
            cc::token_expect_match(c, lex::LexTokenRightParen, plb0);
            d->name = id.name;
            d->loc = id.loc;
            cc::attribute_merge(&d->at, &id.at);
            if (id.has_func) {
                d->psyms = id.psyms, d->npsyms = id.npsyms, d->kr = id.kr,
                d->has_func = true;
                d->plb = id.plb, d->ple = id.ple;
            }
            inner = true;
        }
    } else if (cc::token_is(c, lex::LexTokenIdentifier) &&
               !cc::token_keyword(cc::tok(c))) {
        d->name = cc::tok(c)->id;
        d->loc = cc::tok(c)->loc;
        if (!abstract_ok) /* an error before the declaration ends declares it, invalid (cc_recovery_restore) */
            c->decl_name = d->name, c->decl_loc = d->loc,
            c->decl_depth = c->depth;
        cc::next(c);
    } else if (!abstract_ok) {
        /* clang: a '(' that is not a grouping one starts the parameters of a nameless
		   declarator, and the name was expected after it */
        cc::report_fatal(
            c,
            cc::token_is(c, lex::LexTokenLeftParen) ? cc::token_peek(c, 1)->loc
                                                    : cc::tok(c)->loc,
            c->in_struct
                ? "expected member name or ';' after declaration specifiers"
                : "expected identifier or '('");
    } else {
        d->loc =
            cc::tok(c)->loc; /* abstract: where the name would be (clang) */
    }
    cc::attribute_list_parse(c, &d->at);
    for (;;) {
        if (cc::token_accept(c, lex::LexTokenLeftSquare)) {
            if (static_cast<uint32_t>(ns) == scap)
                sufs = cc::declarator_operations_grow(
                    c, sufs, static_cast<uint32_t>(ns), &scap, scap + 1);
            cc::declarator_array_suffix_parse(c, &sufs[ns++], d->name);
        } else if (cc::token_is(c, lex::LexTokenLeftParen)) {
            uint32_t plb = 0;

            cc::next(c);
            plb = cc::tok(c)->loc;
            if (static_cast<uint32_t>(ns) == scap)
                sufs = cc::declarator_operations_grow(
                    c, sufs, static_cast<uint32_t>(ns), &scap, scap + 1);
            if (!cc::declarator_parameter_list_parse(c, &sufs[ns], nullptr))
                [[unlikely]]
                d->invalid = true;
            /* Grouping a name adds no operators: (f)(int x) still defines x.
			 * A pointer/array/function inside the group does take precedence. */
            if (!inops && !d->has_func && ns == 0) {
                d->psyms = sufs[ns].a + sufs[ns].b;
                d->npsyms = sufs[ns].np;
                d->kr = sufs[ns].kr;
                d->has_func = true;
                d->plb = plb, d->ple = c->previous.loc;
            }
            ns++;
        } else {
            break;
        }
        cc::attribute_list_parse(c, &d->at);
    }
    /* assemble: pointers, suffixes reversed, inner ops */
    {
        uint32_t at = c->ndops;
        uint32_t n =
            static_cast<uint32_t>(np) + static_cast<uint32_t>(ns) + inops;

        if (at + n > c->capdops)
            c->dops = cc::declarator_operations_grow(c, c->dops, c->ndops,
                                                     &c->capdops, at + n);
        /* the inner ops sit at [ifirst, ifirst + inops) which is below at */
        if (inner) {
            at = ifirst;
            memmove(&c->dops[at + static_cast<uint32_t>(np) +
                             static_cast<uint32_t>(ns)],
                    &c->dops[ifirst], inops * sizeof(cc::DeclaratorOperation));
            for (int i = 0; i < np; i++)
                c->dops[at + static_cast<uint32_t>(i)] = ptrs[i];
            for (int i = 0; i < ns; i++)
                c->dops[at + static_cast<uint32_t>(np) +
                        static_cast<uint32_t>(i)] = sufs[ns - 1 - i];
        } else {
            for (int i = 0; i < np; i++)
                c->dops[at + static_cast<uint32_t>(i)] = ptrs[i];
            for (int i = 0; i < ns; i++)
                c->dops[at + static_cast<uint32_t>(np) +
                        static_cast<uint32_t>(i)] = sufs[ns - 1 - i];
        }
        *first = at;
        *nops = n;
        c->ndops = at + n;
    }
}

/* clang's limit (ASTContext::getSizeType's 64 bits less the 3 a size in bits takes) */
static bool array_is_too_large(cc::Context *c, cc::AstQualifiedType element,
                               uint64_t count)
{
    U128 bytes = static_cast<U128>(count) * cc::type_size(c, element);

    return bytes >> 61 != 0;
}

cc::AstQualifiedType declarator_apply(cc::Context *c, cc::AstQualifiedType t,
                                      uint32_t first, uint32_t nops)
{
    for (uint32_t i = 0; i < nops; i++) {
        const cc::DeclaratorOperation *o = &c->dops[first + i];

        switch (o->kind) {
        case 0:
            if (cc::type_is_externref(c, t))
                cc::report_error(c, cc::tok(c)->loc,
                                 "pointer to WebAssembly reference type is "
                                 "not allowed");
            if (o->fl & cc::AstTypeFlagBlock) {
                cc::Ctype b = {.kind = cc::AstTypePointer,
                               .flags = cc::AstTypeFlagBlock,
                               .align = cc::pointer_size(c),
                               .size = cc::pointer_size(c),
                               .base = t};

                t = cc::ast_qualified_type(cc::type_intern(c, &b),
                                           o->q & cc::AstQualifierMask);
            } else {
                t = cc::ast_qualified_type(
                    cc::ast_type_index(cc::type_pointer(c, t)),
                    o->q & cc::AstQualifierMask);
            }
            if (o->q & cc::CcDeclaratorQualifierAtomic) /* T *_Atomic */
                t = cc::type_atomic(c, t, 0);
            break;
        case 1:
            if (!cc::type_complete(c, t)) {
                cc::report_error(c, o->loc,
                                 "array has incomplete element type '%s'",
                                 cc::tyname(c, t));
                cc::report_forward_note(c, t);
            }
            if (cc::type_kind(c, t) == cc::AstTypeSveBuiltin)
                cc::report_error(c, o->np,
                                 "array has sizeless element type '%s'",
                                 cc::tyname(c, t));
            if (cc::type_is_function(c, t))
                cc::report_error(c, cc::tok(c)->loc,
                                 "array of functions is not allowed");
            if (o->fl & cc::AstTypeFlagVla)
                t = cc::type_vla(c, t, o->a);
            else if ((cc::type_at(c, t)->flags & cc::AstTypeFlagVla) &&
                     !(o->fl & cc::AstTypeFlagIncomplete))
                /* int a[6][n]: an array of VLAs is one too (its size is known only at run time) */
                t = cc::type_vla(
                    c, t,
                    cc::node_integer_new(
                        c,
                        static_cast<I128>(static_cast<uint64_t>(o->a) |
                                          static_cast<uint64_t>(o->b) << 32),
                        c->t_size, o->np));
            else {
                uint64_t count = static_cast<uint64_t>(o->a) |
                                 static_cast<uint64_t>(o->b) << 32;

                if (!(o->fl & cc::AstTypeFlagIncomplete) &&
                    cc::array_is_too_large(c, t, count)) {
                    std::array<char, 64> text{};

                    cc::report_error(c, o->np,
                                     "array is too large (%s elements)",
                                     cc::grouped_digits(count, &text));
                    count = 1;
                }
                t = cc::type_array(c, t, count, o->fl);
            }
            break;
        case 2:
            if (cc::type_is_array(c, t) || cc::type_is_function(c, t))
                cc::report_error(
                    c, cc::tok(c)->loc, "function cannot return %s type",
                    cc::type_is_array(c, t) ? "array" : "function");
            t = cc::type_function(c, cc::ast_type_unqualified(t),
                                  &c->lists[o->a], o->b, o->fl);
            break;
        }
    }
    return t;
}

cc::AstQualifiedType type_name_parse(cc::Context *c)
{
    cc::DeclarationSpecifiers ds{};
    cc::Declarator d{};
    uint32_t first = 0, nops = 0;
    cc::AstQualifiedType t = 0;

    c->in_tyname++;
    if (!cc::declaration_specifiers_parse(c, &ds, false))
        cc::report_fatal(c, cc::tok(c)->loc, "expected a type");
    c->in_tyname--;
    cc::declarator_parse(c, &d, true, &first, &nops);
    cc::attribute_list_parse(c, &d.at);
    t = cc::declarator_apply(c, ds.ty, first, nops);
    c->ndops = first;
    if (d.name) /* clang: the abstract declarator ends before it */
        cc::report_error(c, d.loc, "expected ')'");
    {
        uint32_t vs = 0;
        if (d.at.vecsize) {
            vs = d.at.vecsize;
        } else {
            vs = ds.at.vecsize;
        }

        /* (__attribute__((vector_size(N))) T) */
        if (vs)
            t = cc::declarator_vector_attribute_apply(c, t, vs, d.loc);
    }
    if (ds.tdef &&
        cc::ast_type_unqualified(t) == cc::ast_type_unqualified(ds.ty)) {
        c->tn_tdef = ds.tdef;
    } else {
        c->tn_tdef = 0;
    }
    return t;
}

} // namespace cc

} // extern "C++"
