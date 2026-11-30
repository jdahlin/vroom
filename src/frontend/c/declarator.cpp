/* vcc front end: declarators */
#include "common/literal.h"
#include "frontend/vector-layout.h"
#include "cc-internal.h"

namespace cc
{

enum {
    CC_DECLARATOR_QUALIFIER_ATOMIC = 8
}; /* dop.q: _Atomic on a pointer (beside Q_*) */

/* ---------------- declarators ---------------- */

/* GNU vector_size modifies the scalar leaf, retaining declarator layers. */
CC_PRIVATE cc::ast_qualified_type
declarator_vector_attribute_apply(cc::Context *c, cc::ast_qualified_type t,
                                  uint32_t size, uint32_t loc)
{
    int kind = AST_TYPE_KIND(c, t);
    if (kind == cc::AST_TYPE_POINTER || kind == cc::AST_TYPE_ARRAY ||
        kind == cc::AST_TYPE_FUNCTION) {
        cc::ctype outer = *AST_TYPE(c, t);
        outer.base =
            cc::declarator_vector_attribute_apply(c, outer.base, size, loc);
        if (kind == cc::AST_TYPE_ARRAY) {
            outer.align = cc::type_alignment(c, outer.base);
            if (!(outer.flags &
                  (cc::AST_TYPE_FLAG_VLA | cc::AST_TYPE_FLAG_INCOMPLETE)))
                outer.size = cc::type_size(c, outer.base) * outer.n;
        }
        return AST_QUALIFIED_TYPE(cc::type_intern(c, &outer),
                                  AST_QUALIFIED_TYPE_QUALIFIERS(t));
    }
    if (cc::type_is_bitint(c, t)) {
        cc::report_error(
            c, loc,
            "vector integer elements wider than 128 bits are not supported");
        return t;
    }
    if (kind == cc::AST_TYPE_BOOL || !cc::type_is_arithmetic(c, t) ||
        cc::type_is_complex(c, t) || !cc::type_size(c, t) ||
        !vector_size_fits(size, cc::type_size(c, t))) {
        cc::report_error(c, loc, "invalid vector element type '%s'",
                         cc::tyname(c, t));
        return t;
    }
    /* (the element's qualifiers are not the vector's: clang assigns to a vector of const short, and libc++'s
	   __simd_vector<const char16_t, N> is one) */
    return AST_QUALIFIED_TYPE(
        AST_QUALIFIED_TYPE_INDEX(cc::type_vector(c, t, size)), 0);
}

/* false when the list did not end in its ')' (the declaration is invalid, clang) */
static bool declarator_parameter_list_parse(cc::Context *c,
                                            cc::DeclaratorOperation *op,
                                            const attrs *leading)
{
    cc::IdList ptys, psyms;
    int fl = 0;
    uint32_t
        open = c->prevloc,
        voidat =
            0; /* the '('; a 'void' that is not alone (clang: after the list) */

    cc::id_list_init(&ptys);
    cc::id_list_init(&psyms);
    cc::scope_open(c);
    op->kr = false;
    if (!c->in_proto)
        c->nptag = 0;
    if (cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN)) {
        if (cc::keyword_map != cc::keyword_map_c23)
            fl |= cc::AST_TYPE_FLAG_NO_PROTOTYPE;
    } else if (cc::token_is_keyword(c, cc::KW_void) &&
               cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_RIGHT_PAREN) {
        cc::next(c);
    } else if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER) &&
               !cc::token_keyword(cc::tok(c)) &&
               !cc::token_is_typedef_name(c, cc::tok(c)) &&
               (cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_COMMA ||
                cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_RIGHT_PAREN)) {
        /* K&R identifier list: int for now, the declarations before the body set the types */
        fl |= cc::AST_TYPE_FLAG_NO_PROTOTYPE;
        op->kr = true;
        for (;;) {
            uint32_t s;

            if (!cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER) ||
                cc::token_keyword(cc::tok(c)))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, cc::tok(c)->id,
                               cc::type_basic(cc::AST_TYPE_INT),
                               cc::tok(c)->loc);
            c->syms[s].flags |= cc::AST_SYMBOL_FLAG_PARAMETER;
            c->syms[s].sc = cc::AST_STORAGE_AUTO;
            cc::id_list_append(c, &psyms, s);
            cc::next(c);
            if (!cc::token_accept(c, lex::LEX_TOKEN_COMMA))
                break;
        }
    } else {
        if (!c->in_proto)
            c->nptag = 0;
        c->in_proto++;
        for (;;) {
            cc::DeclarationSpecifiers ds;
            cc::Declarator d;
            uint32_t first, nops, s;
            cc::ast_qualified_type t;

            if (cc::token_accept(c, lex::LEX_TOKEN_ELLIPSIS)) {
                fl |= cc::AST_TYPE_FLAG_VARIADIC;
                break;
            }
            if (!cc::declaration_specifiers_parse(c, &ds, true)) {
                /* clang: an implicit-int parameter is only an error outside system headers */
                if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER) &&
                    !cc::token_keyword(cc::tok(c)) &&
                    pp::location_is_in_system_header(c->p, cc::tok(c)->loc)) {
                    memset(&ds, 0, sizeof(ds));
                    ds.ty = cc::type_basic(cc::AST_TYPE_INT);
                    ds.loc = cc::tok(c)->loc;
                } else if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER)) {
                    cc::declaration_specifiers_unknown_type_report(c, &ds,
                                                                   true);
                } else {
                    cc::report_fatal(c, cc::tok(c)->loc,
                                     "expected parameter declarator");
                }
            }
            if (leading && !ptys.n) {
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
            t = cc::declarator_apply(c, ds.ty, first, nops);
            c->ndops = first;
            {
                /* int __attribute__((vector_size(16))) p: a vector parameter, as a declaration */
                uint32_t vs;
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
                uint32_t fa;
                if (d.at.fnabi) {
                    fa = d.at.fnabi;
                } else {
                    fa = ds.at.fnabi;
                }

                if (unlikely(fa)) {
                    int conv;
                    if (fa ==
                        (CC_WIN64(c) ? cc::CC_FNABI_MS : cc::CC_FNABI_SYSV)) {
                        conv = cc::CC_FNABI_DEFAULT;
                    } else {
                        conv = static_cast<int>(fa);
                    }
                    cc::ast_qualified_type ft = cc::ty_fnabi(c, t, conv);

                    if (ft)
                        t = ft;
                }
            }
            /* adjustments (C11 6.7.6.3p7-8) */
            uint32_t vsize = 0;

            int pk = AST_TYPE_KIND(c, t);

            if (pk == cc::AST_TYPE_ARRAY) {
                const cc::DeclaratorOperation *ad;
                if (nops) {
                    ad = &c->dops[first + nops - 1];
                } else {
                    ad = nullptr;
                }
                int q;
                if (ad && ad->kind == 1) {
                    q = static_cast<int>(ad->q);
                } else {
                    q = 0;
                }

                /* int a[n++]: the size is still evaluated on entry (cc_function_definition_parse) */
                if ((AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_VLA) &&
                    AST_TYPE(c, t)->n &&
                    cc::expression_has_side_effects(c, AST_TYPE(c, t)->n))
                    vsize = AST_TYPE(c, t)->n;
                t = AST_QUALIFIED_TYPE(
                    AST_QUALIFIED_TYPE_INDEX(
                        cc::type_pointer(c, AST_TYPE(c, t)->base)),
                    q);
            } else if (pk == cc::AST_TYPE_FUNCTION) {
                t = cc::type_pointer(c, t);
            } else if (unlikely(pk == cc::AST_TYPE_VOID)) {
                if (!d.name && !ptys.n &&
                    !cc::token_is(c, lex::LEX_TOKEN_COMMA) &&
                    !AST_QUALIFIED_TYPE_QUALIFIERS(t))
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
            cc::id_list_append(c, &ptys, t);
            if (d.name) {
                uint32_t o = cc::symbol_lookup(c, d.name);

                if (o && c->syms[o].depth == c->depth &&
                    (c->syms[o].flags & cc::AST_SYMBOL_FLAG_PARAMETER)) {
                    cc::report_error(c, d.loc,
                                     "redefinition of parameter '%.*s'",
                                     CC_IDENTIFIER(d.name));
                    cc::report_note(c, c->syms[o].loc,
                                    "previous declaration is here");
                    d.name = 0; /* clang: the parameter loses its name */
                }
            }
            uint32_t selected;
            if (d.loc) {
                selected = d.loc;
            } else {
                selected = ds.loc;
            }
            s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, d.name, t, selected);
            c->syms[s].tdef = cc::typedef_sugar_declared(c, ds.tdef, ds.ty, t);
            c->syms[s].flags |=
                cc::AST_SYMBOL_FLAG_PARAMETER |
                ((d.at.nonnull | ds.at.nonnull) ? cc::AST_SYMBOL_FLAG_NONNULL
                                                : 0) |
                (ds.invalid ? cc::AST_SYMBOL_FLAG_INVALID : 0);
            if (unlikely(ds.invalid))
                cc::report_delayed_bug(c, d.loc,
                                       "an invalid parameter without an error");
            c->syms[s].body =
                vsize; /* parameters: a decayed VLA's size expression with side effects */
            if (ds.sc == cc::AST_STORAGE_REGISTER) {
                c->syms[s].sc = cc::AST_STORAGE_REGISTER;
            } else {
                c->syms[s].sc = cc::AST_STORAGE_AUTO;
            }
            cc::symbol_bind(c, s);
            cc::id_list_append(c, &psyms, s);
            if (!cc::token_accept(c, lex::LEX_TOKEN_COMMA))
                break;
        }
        c->in_proto--;
    }
    if (unlikely(voidat)) /* the list parsed: "(int, void)", "(void, int)" */
        cc::report_error(
            c, voidat,
            "'void' must be the first and only parameter if specified");
    cc::scope_close_prototype(c);
    bool ok = cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN);

    cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_PAREN, open);
    op->kind = 2;
    op->fl = static_cast<uint16_t>(fl);
    op->a = cc::id_list_freeze(c, &ptys);
    op->b = ptys.n;
    op->np = psyms.n;
    /* the parameter syms follow the types */
    cc::id_list_freeze(c, &psyms);
    return ok;
}

static void declarator_array_suffix_parse(cc::Context *c,
                                          cc::DeclaratorOperation *op,
                                          uint32_t name)
{
    int q = 0;

    op->kind = 1;
    op->loc = c->prevloc;
    op->fl = 0;
    for (;;) {
        int kw = cc::token_keyword(cc::tok(c));

        if (kw == cc::KW_static) {
            cc::next(c);
        } else if (kw == cc::KW_const || kw == cc::KW___const ||
                   kw == cc::KW___const__) {
            q |= cc::AST_QUALIFIER_CONST, cc::next(c);
        } else if (kw == cc::KW_volatile || kw == cc::KW___volatile__ ||
                   kw == cc::KW___volatile) {
            q |= cc::AST_QUALIFIER_VOLATILE, cc::next(c);
        } else if (kw == cc::KW_restrict || kw == cc::KW___restrict ||
                   kw == cc::KW___restrict__) {
            q |= cc::AST_QUALIFIER_RESTRICT, cc::next(c);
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
    if (cc::token_accept(c, lex::LEX_TOKEN_RIGHT_SQUARE)) {
        op->fl = cc::AST_TYPE_FLAG_INCOMPLETE;
        return;
    }
    if (cc::token_is(c, lex::LEX_TOKEN_STAR) &&
        cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_RIGHT_SQUARE) {
        cc::next(c), cc::next(c);
        op->fl = cc::AST_TYPE_FLAG_VLA;
        op->a = 0;
        return;
    }
    {
        uint32_t n = cc::node_rvalue(c, cc::assignment_parse(c));
        i128 v;
        cc::Value bound;

        cc::token_expect(c, lex::LEX_TOKEN_RIGHT_SQUARE, "']'");
        if (!cc::type_is_integer(c, AST_NODE(n)->ty)) {
            pp::diag_span r = cc::node_range(c, n);

            cc::report(c, "error", AST_NODE(n)->loc, &r, 1, nullptr, 0,
                       "size of array has non-integer type '%s'",
                       cc::tyname(c, AST_NODE(n)->ty));
            v = 1;
        } else if (!cc::constant_eval(c, n, &bound) ||
                   bound.kind != cc::CC_VALUE_INTEGER ||
                   (!bound.ice && cc::expression_has_side_effects(c, n))) {
            /* Knowing the value of (callback(), 1) does not make its
			   evaluation optional. Keep effectful bounds in the VLA type.
			   An ICE may contain unevaluated calls in a short-circuit arm. */
            op->fl = cc::AST_TYPE_FLAG_VLA;
            op->a = n;
            return;
        } else {
            v = bound.i;
        }
        if (v < 0) {
            pp::diag_span r = cc::node_range(c, n);

            if (name)
                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "'%.*s' declared as an array with a negative size",
                           CC_IDENTIFIER(name));
            else
                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "array size is negative");
            v = 1;
        }
        if (unlikely(v == 0))
            CC_REPORT_EXTENSION(c, "zero-length-array", cc::warning_group_gnu,
                                cc::node_range(c, n).b,
                                "zero size arrays are an extension");
        op->a = static_cast<uint32_t>(static_cast<uint64_t>(v));
        op->b = static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32);
    }
}

static bool declarator_nested_parse(cc::Context *c, bool abstract_ok)
{
    const pp::ptok *t = cc::token_peek(c, 1);
    int kw = cc::token_keyword(t);

    if (t->kind == lex::LEX_TOKEN_STAR || t->kind == lex::LEX_TOKEN_CARET)
        return true;
    if (t->kind == lex::LEX_TOKEN_LEFT_PAREN)
        return true; /* "((": only a nested declarator (an abstract one or a named one) */
    if (t->kind == lex::LEX_TOKEN_LEFT_SQUARE)
        return abstract_ok;
    if (kw == cc::KW___attribute__ || kw == cc::KW___attribute)
        return true;
    if (t->kind == lex::LEX_TOKEN_IDENTIFIER && !kw &&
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
    cc::DeclaratorOperation *p;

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

CC_PRIVATE void declarator_parse(cc::Context *c, cc::Declarator *d,
                                 bool abstract_ok, uint32_t *first,
                                 uint32_t *nops)
{
    cc::DeclaratorOperation ptrbuf[16], sufbuf[8], *ptrs = ptrbuf,
                                                   *sufs = sufbuf;
    uint32_t pcap = 16, scap = 8;
    int np = 0, ns = 0;
    uint32_t ifirst = 0, inops = 0;
    bool inner = false;
    cc::Declarator id;

    if (port::stack_guard_low()) /* int (((((... nests declarators */
        cc::report_fatal(c, cc::tok(c)->loc, "declarator nested too deeply");

    memset(d, 0, sizeof(*d));
    d->loc = cc::tok(c)->loc;
    for (;;) {
        if (cc::token_is(c, lex::LEX_TOKEN_STAR) ||
            cc::token_is(
                c,
                lex::
                    LEX_TOKEN_CARET)) { /* ^: a block pointer (Darwin SDK prototypes) */
            int q = 0, blk = cc::token_is(c, lex::LEX_TOKEN_CARET);

            cc::next(c);

            for (;;) {
                int kw = cc::token_keyword(cc::tok(c));

                if (kw == cc::KW_const || kw == cc::KW___const ||
                    kw == cc::KW___const__)
                    q |= cc::AST_QUALIFIER_CONST;
                else if (kw == cc::KW_volatile || kw == cc::KW___volatile__ ||
                         kw == cc::KW___volatile)
                    q |= cc::AST_QUALIFIER_VOLATILE;
                else if (kw == cc::KW_restrict || kw == cc::KW___restrict ||
                         kw == cc::KW___restrict__)
                    q |= cc::AST_QUALIFIER_RESTRICT;
                else if (kw == cc::KW__Atomic)
                    q |= cc::CC_DECLARATOR_QUALIFIER_ATOMIC;
                else if (cc::token_is_nullability(c, cc::tok(c)))
                    ;
                else if (kw == cc::KW___attribute__ ||
                         kw == cc::KW___attribute ||
                         (cc::token_is(c, lex::LEX_TOKEN_LEFT_SQUARE) &&
                          cc::token_peek(c, 1)->kind ==
                              lex::LEX_TOKEN_LEFT_SQUARE)) {
                    cc::attribute_list_parse(c, &d->at);
                    continue;
                } else
                    break;
                cc::next(c);
            }
            if (static_cast<uint32_t>(np) == pcap)
                ptrs = cc::declarator_operations_grow(
                    c, ptrs, static_cast<uint32_t>(np), &pcap, pcap + 1);
            ptrs[np++] = VCC_LITERAL(
                cc::DeclaratorOperation, .kind = 0, .q = (uint8_t)q,
                .fl = (uint16_t)(blk ? cc::AST_TYPE_FLAG_BLOCK : 0));
            continue;
        }
        if (cc::token_is_keyword(c, cc::KW___attribute__) ||
            cc::token_is_keyword(c, cc::KW___attribute)) {
            cc::attribute_list_parse(c, &d->at);
            continue;
        }
        break;
    }
    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN) &&
        cc::declarator_nested_parse(c, abstract_ok)) {
        uint32_t plb0 = cc::tok(c)->loc;

        cc::next(c);
        cc::attribute_list_parse(c, &d->at);
        if (abstract_ok && cc::token_is_declaration_start(c, cc::tok(c))) {
            /* (attributes type ...) starts an abstract function parameter
			   list, while (attributes *name) still groups a declarator. */
            attrs leading = d->at;
            memset(&d->at, 0, sizeof d->at);
            if (!cc::declarator_parameter_list_parse(c, &sufs[ns], &leading))
                d->invalid = true;
            d->psyms = sufs[ns].a + sufs[ns].b;
            d->npsyms = sufs[ns].np;
            d->kr = sufs[ns].kr, d->has_func = true;
            d->plb = plb0, d->ple = c->prevloc;
            ns++;
        } else {
            cc::declarator_parse(c, &id, abstract_ok, &ifirst, &inops);
            cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_PAREN, plb0);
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
    } else if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER) &&
               !cc::token_keyword(cc::tok(c))) {
        d->name = cc::tok(c)->id;
        d->loc = cc::tok(c)->loc;
        if (unlikely(c->field_uses))
            cc::field_uses_name_keep(c);
        if (!abstract_ok) /* an error before the declaration ends declares it, invalid (cc_recovery_restore) */
            c->decl_name = d->name, c->decl_loc = d->loc,
            c->decl_depth = c->depth;
        cc::next(c);
    } else if (!abstract_ok) {
        /* clang: a '(' that is not a grouping one starts the parameters of a nameless
		   declarator, and the name was expected after it */
        cc::report_fatal(
            c,
            cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)
                ? cc::token_peek(c, 1)->loc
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
        if (cc::token_accept(c, lex::LEX_TOKEN_LEFT_SQUARE)) {
            if (static_cast<uint32_t>(ns) == scap)
                sufs = cc::declarator_operations_grow(
                    c, sufs, static_cast<uint32_t>(ns), &scap, scap + 1);
            cc::declarator_array_suffix_parse(c, &sufs[ns++], d->name);
        } else if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) {
            uint32_t plb;

            cc::next(c);
            plb = cc::tok(c)->loc;
            if (static_cast<uint32_t>(ns) == scap)
                sufs = cc::declarator_operations_grow(
                    c, sufs, static_cast<uint32_t>(ns), &scap, scap + 1);
            if (unlikely(!cc::declarator_parameter_list_parse(c, &sufs[ns],
                                                              nullptr)))
                d->invalid = true;
            /* Grouping a name adds no operators: (f)(int x) still defines x.
			 * A pointer/array/function inside the group does take precedence. */
            if (!inops && !d->has_func && ns == 0) {
                d->psyms = sufs[ns].a + sufs[ns].b;
                d->npsyms = sufs[ns].np;
                d->kr = sufs[ns].kr;
                d->has_func = true;
                d->plb = plb, d->ple = c->prevloc;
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

CC_PRIVATE cc::ast_qualified_type declarator_apply(cc::Context *c,
                                                   cc::ast_qualified_type t,
                                                   uint32_t first,
                                                   uint32_t nops)
{
    for (uint32_t i = 0; i < nops; i++) {
        const cc::DeclaratorOperation *o = &c->dops[first + i];

        switch (o->kind) {
        case 0:
            if (o->fl & cc::AST_TYPE_FLAG_BLOCK) {
                cc::ctype b = {.kind = cc::AST_TYPE_POINTER,
                               .flags = cc::AST_TYPE_FLAG_BLOCK,
                               .align = CC_PTRSIZE(c),
                               .size = CC_PTRSIZE(c),
                               .base = t};

                t = AST_QUALIFIED_TYPE(cc::type_intern(c, &b),
                                       o->q & cc::AST_QUALIFIER_MASK);
            } else {
                t = AST_QUALIFIED_TYPE(
                    AST_QUALIFIED_TYPE_INDEX(cc::type_pointer(c, t)),
                    o->q & cc::AST_QUALIFIER_MASK);
            }
            if (o->q &
                cc::CC_DECLARATOR_QUALIFIER_ATOMIC) /* AST_TYPE *_Atomic */
                t = cc::type_atomic(c, t, 0);
            break;
        case 1:
            if (!cc::type_complete(c, t)) {
                cc::report_error(c, o->loc,
                                 "array has incomplete element type '%s'",
                                 cc::tyname(c, t));
                cc::report_forward_note(c, t);
            }
            if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_SVE_BUILTIN)
                cc::report_error(c, o->np,
                                 "array has sizeless element type '%s'",
                                 cc::tyname(c, t));
            if (cc::type_is_function(c, t))
                cc::report_error(c, cc::tok(c)->loc,
                                 "array of functions is not allowed");
            if (o->fl & cc::AST_TYPE_FLAG_VLA)
                t = cc::type_vla(c, t, o->a);
            else if ((AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_VLA) &&
                     !(o->fl & cc::AST_TYPE_FLAG_INCOMPLETE))
                /* int a[6][n]: an array of VLAs is one too (its size is known only at run time) */
                t = cc::type_vla(
                    c, t,
                    cc::node_integer_new(
                        c,
                        static_cast<i128>(static_cast<uint64_t>(o->a) |
                                          static_cast<uint64_t>(o->b) << 32),
                        c->t_size, o->np));
            else
                t = cc::type_array(c, t,
                                   static_cast<uint64_t>(o->a) |
                                       static_cast<uint64_t>(o->b) << 32,
                                   o->fl);
            break;
        case 2:
            if (cc::type_is_array(c, t) || cc::type_is_function(c, t))
                cc::report_error(
                    c, cc::tok(c)->loc, "function cannot return %s type",
                    cc::type_is_array(c, t) ? "array" : "function");
            t = cc::type_function(c, AST_QUALIFIED_TYPE_UNQUALIFIED(t),
                                  &c->lists[o->a], o->b, o->fl);
            break;
        }
    }
    return t;
}

CC_PRIVATE cc::ast_qualified_type type_name_parse(cc::Context *c)
{
    cc::DeclarationSpecifiers ds;
    cc::Declarator d;
    uint32_t first, nops;
    cc::ast_qualified_type t;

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
        uint32_t vs;
        if (d.at.vecsize) {
            vs = d.at.vecsize;
        } else {
            vs = ds.at.vecsize;
        }

        /* (__attribute__((vector_size(AST_NODE))) AST_TYPE) */
        if (vs)
            t = cc::declarator_vector_attribute_apply(c, t, vs, d.loc);
    }
    if (ds.tdef && AST_QUALIFIED_TYPE_UNQUALIFIED(t) ==
                       AST_QUALIFIED_TYPE_UNQUALIFIED(ds.ty)) {
        c->tn_tdef = ds.tdef;
    } else {
        c->tn_tdef = 0;
    }
    return t;
}

} // namespace cc
