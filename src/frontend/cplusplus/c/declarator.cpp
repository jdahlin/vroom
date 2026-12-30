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
AstQualifiedType declarator_vector_attribute_apply(Context *c,
                                                   AstQualifiedType t,
                                                   uint32_t size, uint32_t loc)
{
    int kind = type_kind(c, t);
    if (kind == AstTypePointer || kind == AstTypeArray ||
        kind == AstTypeFunction) {
        Ctype outer = *type_at(c, t);
        outer.base =
            declarator_vector_attribute_apply(c, outer.base, size, loc);
        if (kind == AstTypeArray) {
            outer.align = type_alignment(c, outer.base);
            if (!(outer.flags & (AstTypeFlagVla | AstTypeFlagIncomplete)))
                outer.size = type_size(c, outer.base) * outer.n;
        }
        return ast_qualified_type(type_intern(c, &outer),
                                  ast_type_qualifiers(t));
    }
    if (type_is_bitint(c, t)) {
        report_error(
            c, loc,
            "vector integer elements wider than 128 bits are not supported");
        return t;
    }
    if (kind == AstTypeBool || !type_is_arithmetic(c, t) ||
        type_is_complex(c, t) || !type_size(c, t) ||
        !vector_size_fits(size, type_size(c, t))) {
        report_error(c, loc, "invalid vector element type '%s'", tyname(c, t));
        return t;
    }
    /* (the element's qualifiers are not the vector's: clang assigns to a vector of const short, and libc++'s
	   __simd_vector<const char16_t, N> is one) */
    return ast_qualified_type(ast_type_index(type_vector(c, t, size)), 0);
}

/* false when the list did not end in its ')' (the declaration is invalid, clang) */
static bool declarator_parameter_list_parse(Context *c, DeclaratorOperation *op,
                                            const Attrs *leading)
{
    IdList ptys, psyms;
    int fl = 0;
    uint32_t
        open = c->previous.loc,
        voidat =
            0; /* the '('; a 'void' that is not alone (clang: after the list) */

    uint32_t prefer = 0;

    id_list_init(c, &ptys);
    id_list_init(c, &psyms);
    scope_open(c);
    op->kr = false;
    if (!c->in_proto)
        c->prototype_tags.clear();
    if (token_is(c, lex::LexTokenRightParen)) {
        if (keyword_map != keyword_map_c23)
            fl |= AstTypeFlagNoPrototype;
    } else if (token_is_keyword(c, KW_void) &&
               token_peek(c, 1)->kind == lex::LexTokenRightParen) {
        next(c);
    } else if (token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c)) &&
               !token_is_typedef_name(c, tok(c)) &&
               (token_peek(c, 1)->kind == lex::LexTokenComma ||
                token_peek(c, 1)->kind == lex::LexTokenRightParen)) {
        /* K&R identifier list: int for now, the declarations before the body set the types */
        fl |= AstTypeFlagNoPrototype;
        op->kr = true;
        for (;;) {
            uint32_t s = 0;

            if (!token_is(c, lex::LexTokenIdentifier) || token_keyword(tok(c)))
                report_fatal(c, tok(c)->loc, "expected identifier");
            s = symbol_new(c, AstSymbolVariable, tok(c)->id,
                           type_basic(AstTypeInt), tok(c)->loc);
            c->syms[s].flags |= AstSymbolFlagParameter;
            c->syms[s].sc = AstStorageAuto;
            id_list_append(&psyms, s);
            next(c);
            if (!token_accept(c, lex::LexTokenComma))
                break;
        }
    } else {
        if (!c->in_proto)
            c->prototype_tags.clear();
        c->in_proto++;
        for (;;) {
            DeclarationSpecifiers ds{};
            Declarator d{};
            uint32_t first = 0, nops = 0, s = 0;
            AstQualifiedType t = 0;

            if (token_accept(c, lex::LexTokenEllipsis)) {
                fl |= AstTypeFlagVariadic;
                break;
            }
            if (!declaration_specifiers_parse(c, &ds, true)) {
                /* clang: an implicit-int parameter is only an error outside system headers */
                if (token_is(c, lex::LexTokenIdentifier) &&
                    !token_keyword(tok(c)) &&
                    pp::location_is_in_system_header(c->p, tok(c)->loc)) {
                    memset(&ds, 0, sizeof(ds));
                    ds.ty = type_basic(AstTypeInt);
                    ds.loc = tok(c)->loc;
                } else if (token_is(c, lex::LexTokenIdentifier)) {
                    declaration_specifiers_unknown_type_report(c, &ds, true);
                } else {
                    report_fatal(c, tok(c)->loc,
                                 "expected parameter declarator");
                }
            }
            if (leading && ptys.empty()) {
                attribute_merge(&ds.at, leading);
                if (leading->mode) {
                    int kind = attribute_mode_kind(c, leading->mode,
                                                   type_is_signed(c, ds.ty));
                    if (kind)
                        ds.ty = type_basic(kind);
                }
            }
            if (ds.constexpr_)
                report_error(c, ds.loc,
                             "function parameter cannot be constexpr");
            declarator_parse(c, &d, true, &first, &nops);
            if (!d.name && !d.loc)
                d.loc =
                    tok(c)
                        ->loc; /* an unnamed parameter: where its name would be (clang) */
            attribute_list_parse(c, &d.at);
            prefer += d.at.enable_if + ds.at.enable_if;
            t = declarator_apply(c, ds.ty, first, nops);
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
                    t = declarator_vector_attribute_apply(c, t, vs, d.loc);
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
                    if (fa ==
                        (target_is_windows(c) ? CcFnabiMs : CcFnabiSysv)) {
                        conv = CcFnabiDefault;
                    } else {
                        conv = static_cast<int>(fa);
                    }
                    AstQualifiedType ft = ty_fnabi(c, t, conv);

                    if (ft)
                        t = ft;
                }
            }
            /* adjustments (C11 6.7.6.3p7-8) */
            uint32_t vsize = 0;

            int pk = type_kind(c, t);

            if (pk == AstTypeArray) {
                const DeclaratorOperation *ad = nullptr;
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
                if ((type_at(c, t)->flags & AstTypeFlagVla) &&
                    type_at(c, t)->n &&
                    expression_has_side_effects(c, type_at(c, t)->n))
                    vsize = type_at(c, t)->n;
                t = ast_qualified_type(
                    ast_type_index(type_pointer(c, type_at(c, t)->base)), q);
            } else if (pk == AstTypeFunction) {
                t = type_pointer(c, t);
            } else if (pk == AstTypeVoid) [[unlikely]] {
                if (!d.name && ptys.empty() &&
                    !token_is(c, lex::LexTokenComma) && !ast_type_qualifiers(t))
                    break; /* "(void void)" after its error, "(void;": still no parameters */
                /* "(int a, void)", "(void x)": clang's errors (where the name would be);
				   the parameter is invalid */
                if (d.name)
                    report_error(c, d.loc, "argument may not have 'void' type");
                else if (!voidat)
                    voidat = tok(c)->loc;
                ds.invalid = true;
            }
            id_list_append(&ptys, t);
            if (d.name) {
                uint32_t o = symbol_lookup(c, d.name);

                if (o && c->syms[o].depth == c->depth &&
                    (c->syms[o].flags & AstSymbolFlagParameter)) {
                    report_error(c, d.loc, "redefinition of parameter '%.*s'",
                                 identifier_length(d.name),
                                 identifier_string(d.name));
                    report_note(c, c->syms[o].loc,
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
            s = symbol_new(c, AstSymbolVariable, d.name, t, selected);
            c->syms[s].tdef = typedef_sugar_declared(c, ds.tdef, ds.ty, t);
            c->syms[s].flags |=
                AstSymbolFlagParameter |
                ((d.at.nonnull | ds.at.nonnull)
                     ? static_cast<uint32_t>(AstSymbolFlagNonnull)
                     : 0) |
                (ds.invalid ? static_cast<uint32_t>(AstSymbolFlagInvalid) : 0);
            if (ds.invalid) [[unlikely]]
                report_delayed_bug(c, d.loc,
                                   "an invalid parameter without an error");
            c->syms[s].body =
                vsize; /* parameters: a decayed VLA's size expression with side effects */
            if (ds.sc == AstStorageRegister) {
                c->syms[s].sc = AstStorageRegister;
            } else {
                c->syms[s].sc = AstStorageAuto;
            }
            symbol_bind(c, s);
            id_list_append(&psyms, s);
            if (!token_accept(c, lex::LexTokenComma))
                break;
        }
        c->in_proto--;
    }
    if (voidat) [[unlikely]] /* the list parsed: "(int, void)", "(void, int)" */
        report_error(
            c, voidat,
            "'void' must be the first and only parameter if specified");
    scope_close_prototype(c);
    c->param_prefer = prefer;
    bool ok = token_is(c, lex::LexTokenRightParen);

    token_expect_match(c, lex::LexTokenRightParen, open);
    op->kind = 2;
    op->fl = static_cast<uint16_t>(fl);
    op->a = id_list_freeze(c, &ptys);
    op->b = ptys.size();
    op->np = psyms.size();
    /* the parameter syms follow the types */
    id_list_freeze(c, &psyms);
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

static void declarator_array_suffix_parse(Context *c, DeclaratorOperation *op,
                                          uint32_t name)
{
    int q = 0;

    op->kind = 1;
    op->loc = c->previous.loc;
    op->fl = 0;
    for (;;) {
        int kw = token_keyword(tok(c));

        if (kw == KW_static) {
            next(c);
        } else if (kw == KW_const || kw == KW___const || kw == KW___const__) {
            q |= AstQualifierConst, next(c);
        } else if (kw == KW_volatile || kw == KW___volatile__ ||
                   kw == KW___volatile) {
            q |= AstQualifierVolatile, next(c);
        } else if (kw == KW_restrict || kw == KW___restrict ||
                   kw == KW___restrict__) {
            q |= AstQualifierRestrict, next(c);
        } else if (token_is_nullability(c, tok(c))) {
            next(c);
        } else {
            break;
        }
    }
    op->q = static_cast<uint8_t>(q);
    op->np =
        tok(c)
            ->loc; /* where the size is written (an array of VLAs: its size node) */
    if (token_accept(c, lex::LexTokenRightSquare)) {
        op->fl = AstTypeFlagIncomplete;
        return;
    }
    if (token_is(c, lex::LexTokenStar) &&
        token_peek(c, 1)->kind == lex::LexTokenRightSquare) {
        next(c), next(c);
        op->fl = AstTypeFlagVla;
        op->a = 0;
        return;
    }
    {
        uint32_t n = node_rvalue(c, assignment_parse(c));
        I128 v = 0;
        Value bound{};

        token_expect(c, lex::LexTokenRightSquare, "']'");
        if (!type_is_integer(c, node_at(c, n)->ty)) {
            diag::Span r = node_range(c, n);

            report(c, "error", node_at(c, n)->loc, common::vspan(&r, 1), {},
                   "size of array has non-integer type '%s'",
                   tyname(c, node_at(c, n)->ty));
            v = 1;
        } else if (!constant_eval(c, n, &bound) ||
                   bound.kind != CcValueInteger ||
                   (!bound.ice && expression_has_side_effects(c, n))) {
            /* Knowing the value of (callback(), 1) does not make its
			   evaluation optional. Keep effectful bounds in the VLA type.
			   An ICE may contain unevaluated calls in a short-circuit arm. */
            op->fl = AstTypeFlagVla;
            op->a = n;
            return;
        } else {
            v = bound.i;
        }
        bool negative = v < 0 && type_is_signed(c, node_at(c, n)->ty);
        if (!negative && static_cast<U128>(v) >> 64) {
            std::array<char, 64> text{};

            report_error(c, op->np, "array is too large (%s elements)",
                         grouped_digits(static_cast<U128>(v), &text));
            v = 1;
        }
        if (negative) {
            diag::Span r = node_range(c, n);

            if (name)
                report(c, "error", r.b, common::vspan(&r, 1), {},
                       "'%.*s' declared as an array with a negative size",
                       identifier_length(name), identifier_string(name));
            else
                report(c, "error", r.b, common::vspan(&r, 1), {},
                       "array size is negative");
            v = 1;
        }
        if (v == 0) [[unlikely]]
            report_extension(c, "zero-length-array", warning_group_gnu,
                             node_range(c, n).b,
                             "zero size arrays are an extension");
        op->a = static_cast<uint32_t>(static_cast<uint64_t>(v));
        op->b = static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32);
    }
}

static bool declarator_nested_parse(Context *c, bool abstract_ok)
{
    const pp::Ptok *t = token_peek(c, 1);
    int kw = token_keyword(t);

    if (t->kind == lex::LexTokenStar || t->kind == lex::LexTokenCaret)
        return true;
    if (t->kind == lex::LexTokenLeftParen)
        return true; /* "((": only a nested declarator (an abstract one or a named one) */
    if (t->kind == lex::LexTokenLeftSquare)
        return abstract_ok;
    if (kw == KW___attribute__ || kw == KW___attribute)
        return true;
    if (t->kind == lex::LexTokenIdentifier && !kw &&
        !token_is_typedef_name(c, t))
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
static DeclaratorOperation *
declarator_operations_grow(Context *c, DeclaratorOperation *old, uint32_t used,
                           uint32_t *cap, uint32_t need)
{
    uint32_t nc = *cap;
    DeclaratorOperation *p = nullptr;

    if (need > CC_DECLARATOR_OPERATIONS_MAX)
        report_fatal(c, tok(c)->loc, "declarator too complex");
    while (nc < need)
        nc *= 2;
    p = static_cast<DeclaratorOperation *>(heap_allocate(c, nc * sizeof(*p)));
    memcpy(p, old, used * sizeof(*p));
    *cap = nc;
    return p;
}

void declarator_parse(Context *c, Declarator *d, bool abstract_ok,
                      uint32_t *first, uint32_t *nops)
{
    DeclaratorOperation ptrbuf[16], sufbuf[8], *ptrs = ptrbuf, *sufs = sufbuf;
    uint32_t pcap = 16, scap = 8;
    int np = 0, ns = 0;
    uint32_t ifirst = 0, inops = 0;
    bool inner = false;
    Declarator id{};

    if (port::stack_guard_low()) /* int (((((... nests declarators */
        report_fatal(c, tok(c)->loc, "declarator nested too deeply");

    memset(d, 0, sizeof(*d));
    d->loc = tok(c)->loc;
    for (;;) {
        if (token_is(c, lex::LexTokenStar) ||
            token_is(
                c,
                lex::
                    LexTokenCaret)) { /* ^: a block pointer (Darwin SDK prototypes) */
            int q = 0, blk = token_is(c, lex::LexTokenCaret);

            next(c);

            for (;;) {
                int kw = token_keyword(tok(c));

                if (kw == KW_const || kw == KW___const || kw == KW___const__)
                    q |= AstQualifierConst;
                else if (kw == KW_volatile || kw == KW___volatile__ ||
                         kw == KW___volatile)
                    q |= AstQualifierVolatile;
                else if (kw == KW_restrict || kw == KW___restrict ||
                         kw == KW___restrict__)
                    q |= AstQualifierRestrict;
                else if (kw == KW__Atomic)
                    q |= CcDeclaratorQualifierAtomic;
                else if (token_is_nullability(c, tok(c)))
                    ;
                else if (kw == KW___attribute__ || kw == KW___attribute ||
                         (token_is(c, lex::LexTokenLeftSquare) &&
                          token_peek(c, 1)->kind == lex::LexTokenLeftSquare)) {
                    attribute_list_parse(c, &d->at);
                    continue;
                } else
                    break;
                next(c);
            }
            if (static_cast<uint32_t>(np) == pcap)
                ptrs = declarator_operations_grow(
                    c, ptrs, static_cast<uint32_t>(np), &pcap, pcap + 1);
            ptrs[np++] =
                VCC_LITERAL(DeclaratorOperation, .kind = 0, .q = (uint8_t)q,
                            .fl = (uint16_t)(blk ? AstTypeFlagBlock : 0));
            continue;
        }
        if (token_is_keyword(c, KW___attribute__) ||
            token_is_keyword(c, KW___attribute)) {
            attribute_list_parse(c, &d->at);
            continue;
        }
        break;
    }
    if (token_is(c, lex::LexTokenLeftParen) &&
        declarator_nested_parse(c, abstract_ok)) {
        uint32_t plb0 = tok(c)->loc;

        next(c);
        attribute_list_parse(c, &d->at);
        if (abstract_ok && token_is_declaration_start(c, tok(c))) {
            /* (attributes type ...) starts an abstract function parameter
			   list, while (attributes *name) still groups a declarator. */
            Attrs leading = d->at;
            memset(&d->at, 0, sizeof d->at);
            if (!declarator_parameter_list_parse(c, &sufs[ns], &leading))
                d->invalid = true;
            d->psyms = sufs[ns].a + sufs[ns].b;
            d->npsyms = sufs[ns].np;
            d->kr = sufs[ns].kr, d->has_func = true;
            d->plb = plb0, d->ple = c->previous.loc;
            ns++;
        } else {
            declarator_parse(c, &id, abstract_ok, &ifirst, &inops);
            token_expect_match(c, lex::LexTokenRightParen, plb0);
            d->name = id.name;
            d->loc = id.loc;
            attribute_merge(&d->at, &id.at);
            if (id.has_func) {
                d->psyms = id.psyms, d->npsyms = id.npsyms, d->kr = id.kr,
                d->has_func = true;
                d->plb = id.plb, d->ple = id.ple;
            }
            inner = true;
        }
    } else if (token_is(c, lex::LexTokenIdentifier) && !token_keyword(tok(c))) {
        d->name = tok(c)->id;
        d->loc = tok(c)->loc;
        if (!abstract_ok) /* an error before the declaration ends declares it, invalid (cc_recovery_restore) */
            c->decl_name = d->name, c->decl_loc = d->loc,
            c->decl_depth = c->depth;
        next(c);
    } else if (!abstract_ok) {
        /* clang: a '(' that is not a grouping one starts the parameters of a nameless
		   declarator, and the name was expected after it */
        report_fatal(
            c,
            token_is(c, lex::LexTokenLeftParen) ? token_peek(c, 1)->loc
                                                : tok(c)->loc,
            c->in_struct
                ? "expected member name or ';' after declaration specifiers"
                : "expected identifier or '('");
    } else {
        d->loc = tok(c)->loc; /* abstract: where the name would be (clang) */
    }
    attribute_list_parse(c, &d->at);
    for (;;) {
        if (token_accept(c, lex::LexTokenLeftSquare)) {
            if (static_cast<uint32_t>(ns) == scap)
                sufs = declarator_operations_grow(
                    c, sufs, static_cast<uint32_t>(ns), &scap, scap + 1);
            declarator_array_suffix_parse(c, &sufs[ns++], d->name);
        } else if (token_is(c, lex::LexTokenLeftParen)) {
            uint32_t plb = 0;

            next(c);
            plb = tok(c)->loc;
            if (static_cast<uint32_t>(ns) == scap)
                sufs = declarator_operations_grow(
                    c, sufs, static_cast<uint32_t>(ns), &scap, scap + 1);
            if (!declarator_parameter_list_parse(c, &sufs[ns], nullptr))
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
        attribute_list_parse(c, &d->at);
    }
    /* assemble: pointers, suffixes reversed, inner ops */
    {
        uint32_t at = c->ndops;
        uint32_t n =
            static_cast<uint32_t>(np) + static_cast<uint32_t>(ns) + inops;

        if (at + n > c->capdops)
            c->dops = declarator_operations_grow(c, c->dops, c->ndops,
                                                 &c->capdops, at + n);
        /* the inner ops sit at [ifirst, ifirst + inops) which is below at */
        if (inner) {
            at = ifirst;
            memmove(&c->dops[at + static_cast<uint32_t>(np) +
                             static_cast<uint32_t>(ns)],
                    &c->dops[ifirst], inops * sizeof(DeclaratorOperation));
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
static bool array_is_too_large(Context *c, AstQualifiedType element,
                               uint64_t count)
{
    U128 bytes = static_cast<U128>(count) * type_size(c, element);

    return bytes >> 61 != 0;
}

AstQualifiedType declarator_apply(Context *c, AstQualifiedType t,
                                  uint32_t first, uint32_t nops)
{
    for (uint32_t i = 0; i < nops; i++) {
        const DeclaratorOperation *o = &c->dops[first + i];

        switch (o->kind) {
        case 0:
            if (type_is_externref(c, t))
                report_error(c, tok(c)->loc,
                             "pointer to WebAssembly reference type is "
                             "not allowed");
            if (o->fl & AstTypeFlagBlock) {
                Ctype b = {.kind = AstTypePointer,
                           .flags = AstTypeFlagBlock,
                           .align = pointer_size(c),
                           .size = pointer_size(c),
                           .base = t};

                t = ast_qualified_type(type_intern(c, &b),
                                       o->q & AstQualifierMask);
            } else {
                t = ast_qualified_type(ast_type_index(type_pointer(c, t)),
                                       o->q & AstQualifierMask);
            }
            if (o->q & CcDeclaratorQualifierAtomic) /* T *_Atomic */
                t = type_atomic(c, t, 0);
            break;
        case 1:
            if (!type_complete(c, t)) {
                report_error(c, o->loc,
                             "array has incomplete element type '%s'",
                             tyname(c, t));
                report_forward_note(c, t);
            }
            if (type_kind(c, t) == AstTypeSveBuiltin)
                report_error(c, o->np, "array has sizeless element type '%s'",
                             tyname(c, t));
            if (type_is_function(c, t))
                report_error(c, tok(c)->loc,
                             "array of functions is not allowed");
            if (o->fl & AstTypeFlagVla)
                t = type_vla(c, t, o->a);
            else if ((type_at(c, t)->flags & AstTypeFlagVla) &&
                     !(o->fl & AstTypeFlagIncomplete))
                /* int a[6][n]: an array of VLAs is one too (its size is known only at run time) */
                t = type_vla(
                    c, t,
                    node_integer_new(
                        c,
                        static_cast<I128>(static_cast<uint64_t>(o->a) |
                                          static_cast<uint64_t>(o->b) << 32),
                        c->t_size, o->np));
            else {
                uint64_t count = static_cast<uint64_t>(o->a) |
                                 static_cast<uint64_t>(o->b) << 32;

                if (!(o->fl & AstTypeFlagIncomplete) &&
                    array_is_too_large(c, t, count)) {
                    std::array<char, 64> text{};

                    report_error(c, o->np, "array is too large (%s elements)",
                                 grouped_digits(count, &text));
                    count = 1;
                }
                t = type_array(c, t, count, o->fl);
            }
            break;
        case 2:
            if (type_is_array(c, t) || type_is_function(c, t))
                report_error(c, tok(c)->loc, "function cannot return %s type",
                             type_is_array(c, t) ? "array" : "function");
            t = type_function(c, ast_type_unqualified(t), &c->lists[o->a], o->b,
                              o->fl);
            break;
        }
    }
    return t;
}

AstQualifiedType type_name_parse(Context *c)
{
    DeclarationSpecifiers ds{};
    Declarator d{};
    uint32_t first = 0, nops = 0;
    AstQualifiedType t = 0;

    c->in_tyname++;
    if (!declaration_specifiers_parse(c, &ds, false))
        report_fatal(c, tok(c)->loc, "expected a type");
    c->in_tyname--;
    declarator_parse(c, &d, true, &first, &nops);
    attribute_list_parse(c, &d.at);
    t = declarator_apply(c, ds.ty, first, nops);
    c->ndops = first;
    if (d.name) /* clang: the abstract declarator ends before it */
        report_error(c, d.loc, "expected ')'");
    {
        uint32_t vs = 0;
        if (d.at.vecsize) {
            vs = d.at.vecsize;
        } else {
            vs = ds.at.vecsize;
        }

        /* (__attribute__((vector_size(N))) T) */
        if (vs)
            t = declarator_vector_attribute_apply(c, t, vs, d.loc);
    }
    if (ds.tdef && ast_type_unqualified(t) == ast_type_unqualified(ds.ty)) {
        c->tn_tdef = ds.tdef;
    } else {
        c->tn_tdef = 0;
    }
    return t;
}

} // namespace cc

} // extern "C++"
