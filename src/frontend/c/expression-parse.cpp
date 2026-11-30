/* vcc front end: expression parsers: unary, cast, binary, conditional, assignment, comma, sizeof */
#include "common/literal.h"
#include "cc-internal.h"

namespace cc
{

/* ---------------- expressions: unary, cast, binary ---------------- */

/* r: the operand's range for a diagnostic; e (if any) gives it, else r.e is its last token's start */
static uint32_t sizeof_type_build(cc::Context *c, cc::ast_qualified_type t,
                                  uint32_t loc, uint32_t e, pp::diag_span r)
{
    int k = AST_TYPE_KIND(c, t);

    if (k == cc::AST_TYPE_SVE_BUILTIN) {
        cc::report_error(
            c, loc, "invalid application of 'sizeof' to sizeless type '%s'",
            cc::tyname(c, t));
        return cc::node_integer_new(c, 0, c->t_size, loc);
    }
    if (k == cc::AST_TYPE_ARRAY &&
        (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_VLA)) {
        uint32_t n = cc::node_new(c, cc::AST_NODE_SIZEOF_VLA, c->t_size, loc);

        AST_NODE(n)->a = e;
        AST_NODE(n)->b = t;
        return n;
    }
    if (k == cc::AST_TYPE_VOID || k == cc::AST_TYPE_FUNCTION) {
        CC_REPORT_EXTENSION_MICROSOFT(
            c, "sizeof", "pointer-arith", cc::warning_group_pedantic, loc,
            "invalid application of 'sizeof' to a %s type",
            k == cc::AST_TYPE_VOID ? "void" : "function");
        return cc::node_integer_new(c, 1, c->t_size, loc);
    }
    if (!cc::type_complete(c, t)) {
        r = e ? cc::node_range(c, e)
              : VCC_LITERAL(pp::diag_span, r.b, pp::token_end_find(c->p, r.e));
        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "invalid application of 'sizeof' to an incomplete type '%s'",
                   cc::tyname(c, t));
        if (cc::type_is_record(c, t) || k == cc::AST_TYPE_ENUM)
            cc::report_note(c, c->tags[AST_TYPE(c, t)->aux].loc,
                            "forward declaration of '%s'", cc::tyname(c, t));
    }
    return cc::node_integer_new(c, static_cast<i128>(cc::type_size(c, t)),
                                c->t_size, loc);
}

static uint32_t alignof_expression_build(cc::Context *c, uint32_t e)
{
    const cc::node *x = AST_NODE(e);
    uint32_t a = cc::type_alignment(c, x->ty);

    if (x->op == cc::AST_NODE_MEMBER)
        return c->tags[x->b].f[x->c].align;
    if (x->op == cc::AST_NODE_VARIABLE && c->syms[x->a].align > a)
        a = c->syms[x->a].align;
    if (cc::type_is_array(c, x->ty)) {
        cc::ast_qualified_type t = x->ty;

        while (cc::type_is_array(c, t))
            t = AST_TYPE(c, t)->base;
        if (cc::type_alignment(c, t) > a)
            a = cc::type_alignment(c, t);
    }
    return a;
}

static uint32_t unary(cc::Context *c);

/* the operand of sizeof/_Alignof: "( type-name )" gives UINT32_MAX, *ty and its
   span in *r (if r), anything else the (unevaluated) unary expression; '(' is
   consumed before looking at the type */
static uint32_t sizeof_operand_parse(cc::Context *c, cc::ast_qualified_type *ty,
                                     pp::diag_span *r)
{
    uint32_t n;

    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) {
        uint32_t ploc = cc::tok(c)->loc;

        cc::next(c);
        if (cc::token_is_type_start(c, cc::tok(c))) {
            *ty = cc::type_name_parse(c);
            cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_PAREN, ploc);
            if (r)
                *r = VCC_LITERAL(
                    pp::diag_span, ploc,
                    c->prevloc); /* resolved by cc_sizeof_type_build if needed */
            return UINT32_MAX;
        }
        c->unevaluated++;
        n = cc::postfix_parse(c, cc::parenthesized_parse(c, ploc));
        c->unevaluated--;
        return n;
    }
    c->unevaluated++;
    n = unary(c);
    c->unevaluated--;
    return n;
}

static __attribute__((noinline)) uint32_t unary_operator_parse(cc::Context *c)
{
    pp::ptok *t = cc::tok(c);
    uint32_t loc = t->loc, n;
    int kw = cc::token_keyword(t);

    switch (t->kind) {
    case lex::LEX_TOKEN_PLUS_PLUS:
    case lex::LEX_TOKEN_MINUS_MINUS: {
        int op;
        if (t->kind == lex::LEX_TOKEN_PLUS_PLUS) {
            op = cc::AST_NODE_PRE_INCREMENT;
        } else {
            op = cc::AST_NODE_PRE_DECREMENT;
        }

        cc::next(c);
        /* Parenthesized type-names may begin an lvalue compound literal. */
        n = cc::cast_expression_parse(c);
        if (AST_NODE_IS_ERROR(n))
            return n;
        cc::node_require_lvalue(c, n, t->loc);
        if (cc::type_is_complex(c, AST_NODE(n)->ty))
            return cc::complex_increment(c, n, op, loc);
        if ((AST_TYPE(c, AST_NODE(n)->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
            cc::atomic_wide_type_is_wide(c, AST_NODE(n)->ty)) {
            int selected;
            if (op == cc::AST_NODE_PRE_INCREMENT) {
                selected = lex::LEX_TOKEN_PLUS;
            } else {
                selected = lex::LEX_TOKEN_MINUS;
            }
            return cc::atomic_wide_assignment_build(c, n, 0, selected, false,
                                                    loc);
        }
        cc::node_require_scalar(c, n, "increment");
        if (cc::type_is_pointer(c, AST_NODE(n)->ty) &&
            AST_TYPE_KIND(c, AST_TYPE(c, AST_NODE(n)->ty)->base) ==
                cc::AST_TYPE_SVE_BUILTIN)
            cc::report_error(c, loc,
                             "arithmetic on a pointer to sizeless type '%s'",
                             cc::tyname(c, AST_TYPE(c, AST_NODE(n)->ty)->base));
        {
            uint32_t r =
                cc::node_new(c, op,
                             AST_QUALIFIED_TYPE_UNQUALIFIED(
                                 cc::type_unatomic(c, AST_NODE(n)->ty)),
                             loc);

            AST_NODE(r)->a = n;
            return r;
        }
    }
    case lex::LEX_TOKEN_AMPERSAND:
        cc::next(c);
        c->after_amp = cc::token_is(c, lex::LEX_TOKEN_STAR);
        n = cc::cast_expression_parse(c);
        if (AST_NODE_IS_ERROR(n))
            return n;
        cc::array_bounds_warn(c, n, true);
        return cc::address_of_build(
            c, n, loc); /* (cc_address_of_build: &r of a register variable) */
    case lex::LEX_TOKEN_STAR: {
        bool amp = c->after_amp;

        c->after_amp = false;
        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (AST_TYPE_KIND(c, AST_NODE(n)->ty) == cc::AST_TYPE_FUNCTION ||
            AST_NODE_IS_ERROR(n))
            return n;
        n = cc::dereference_build(c, n, loc);
        if (!amp && !c->unevaluated &&
            AST_NODE(n)->op == cc::AST_NODE_DEREFERENCE &&
            AST_TYPE_KIND(c, AST_NODE(n)->ty) == cc::AST_TYPE_VOID) {
            pp::diag_span r = cc::node_range(c, AST_NODE(n)->a);

            cc::report_warning(
                c, "void-ptr-dereference", true, nullptr, loc, &r, 1, nullptr,
                0, "ISO C does not allow indirection on operand of type '%s'",
                cc::tyname(c, AST_NODE(AST_NODE(n)->a)->ty));
        }
        return n;
    }
    case lex::LEX_TOKEN_PLUS:
    case lex::LEX_TOKEN_MINUS:
    case lex::LEX_TOKEN_TILDE: {
        int op = t->kind;

        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (AST_NODE_IS_ERROR(n))
            return n;
        n = cc::node_rvalue(c, n);
        if (cc::type_is_complex(c, AST_NODE(n)->ty))
            return cc::complex_unary(c, op, n, loc);
        if (cc::type_is_vector(c, AST_NODE(n)->ty)
                ? op == lex::LEX_TOKEN_TILDE &&
                      !cc::type_is_integer(c,
                                           AST_TYPE(c, AST_NODE(n)->ty)->base)
                : !cc::type_is_arithmetic(c, AST_NODE(n)->ty) ||
                      (op == lex::LEX_TOKEN_TILDE &&
                       !cc::type_is_integer(c, AST_NODE(n)->ty))) {
            pp::diag_span r = cc::node_range(c, n);

            cc::report(c, "error", loc, &r, 1, nullptr, 0,
                       "invalid argument type '%s' to unary expression",
                       cc::tyname(c, AST_NODE(n)->ty));
            return cc::node_error_new(c, loc);
        }
        {
            uint32_t r =
                cc::node_new(c, cc::AST_NODE_UNARY, AST_NODE(n)->ty, loc);

            AST_NODE(r)->aux = static_cast<uint16_t>(op);
            AST_NODE(r)->a = n;
            if (op == lex::LEX_TOKEN_MINUS) {
                cc::node_span_set(c, r, loc);
                cc::expression_overflow_warn(c, op, r, loc, n, 0);
            }
            return cc::bitint_node_fold(c, r);
        }
    }
    case lex::LEX_TOKEN_EXCLAMATION: {
        uint32_t r;

        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (AST_NODE_IS_ERROR(n))
            return n;
        if (cc::type_is_bool_vector(c, AST_NODE(n)->ty)) {
            r = cc::node_new(c, cc::AST_NODE_UNARY,
                             AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(n)->ty),
                             loc);
            AST_NODE(r)->aux = lex::LEX_TOKEN_TILDE,
            AST_NODE(r)->a = cc::node_rvalue(c, n);
            return r;
        }
        n = cc::condition_scalar(c, cc::node_rvalue(c, n), "'!'");
        r = cc::node_new(c, cc::AST_NODE_UNARY,
                         cc::type_basic(cc::AST_TYPE_INT), loc);
        AST_NODE(r)->aux = lex::LEX_TOKEN_EXCLAMATION;
        AST_NODE(r)->a = n;
        return cc::bitint_node_fold(c, r);
    }
    case lex::LEX_TOKEN_AMPERSAND_AMPERSAND: { /* &&label */
        uint32_t r;

        cc::next(c);
        if (!cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
            cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
        CC_REPORT_EXTENSION_MICROSOFT(c, "&&", "gnu-label-as-value",
                                      cc::warning_group_gnu, loc,
                                      "use of GNU address-of-label extension");
        r = cc::node_new(c, cc::AST_NODE_LABEL_ADDRESS,
                         cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID)),
                         loc);
        AST_NODE(r)->a =
            cc::label_reference(c, cc::tok(c)->id, cc::tok(c)->loc);
        c->labels[AST_NODE(r)->a].addr_taken = 1;
        cc::next(c);
        return r;
    }
    default:
        break;
    }
    switch (kw) {
    case cc::KW_sizeof: {
        cc::ast_qualified_type ty;
        pp::diag_span r;

        cc::next(c);
        n = cc::sizeof_operand_parse(c, &ty, &r);
        if (n == UINT32_MAX) {
            if (cc::token_is(
                    c,
                    lex::LEX_TOKEN_LEFT_BRACE)) { /* sizeof (AST_TYPE){...} */
                uint32_t init, s, cl;

                init = cc::initializer_parse(c, &ty, !c->fn);
                s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, ty, loc);
                cl = cc::node_new_operands(c, cc::AST_NODE_COMPOUND_LITERAL, ty,
                                           loc, init, s);
                AST_NODE(cl)->flags = cc::AST_NODE_FLAG_LVALUE;
                n = cc::postfix_parse(c, cl);
                return cc::sizeof_type_build(c, AST_NODE(n)->ty, loc, n,
                                             VCC_LITERAL(pp::diag_span, 0, 0));
            }
            return cc::sizeof_type_build(c, ty, loc, 0, r);
        }
        if (cc::node_bitfield(c, n))
            cc::report_error(c, loc,
                             "invalid application of 'sizeof' to bit-field");
        return cc::sizeof_type_build(c, AST_NODE(n)->ty, loc, n,
                                     VCC_LITERAL(pp::diag_span, 0, 0));
    }
    case cc::KW__Alignof:
    case cc::KW___alignof__:
    case cc::KW___alignof: {
        cc::ast_qualified_type ty;

        cc::next(c);
        n = cc::sizeof_operand_parse(c, &ty, nullptr);
        if (n == UINT32_MAX) {
            while (cc::type_is_array(c, ty))
                ty = AST_TYPE(c, ty)->base;
            if (AST_TYPE_KIND(c, ty) == cc::AST_TYPE_VOID ||
                AST_TYPE_KIND(c, ty) == cc::AST_TYPE_FUNCTION)
                CC_REPORT_EXTENSION(
                    c, "pointer-arith", cc::warning_group_pedantic, loc,
                    "invalid application of 'alignof' to a %s type",
                    AST_TYPE_KIND(c, ty) == cc::AST_TYPE_VOID ? "void"
                                                              : "function");
            if (AST_TYPE_KIND(c, ty) == cc::AST_TYPE_SVE_BUILTIN)
                cc::report_error(
                    c, loc,
                    "invalid application of 'alignof' to sizeless type '%s'",
                    cc::tyname(c, ty));
            return cc::node_integer_new(c, cc::type_alignment(c, ty), c->t_size,
                                        loc);
        }
        if (AST_TYPE_KIND(c, AST_NODE(n)->ty) == cc::AST_TYPE_SVE_BUILTIN)
            cc::report_error(
                c, loc,
                "invalid application of 'alignof' to sizeless type '%s'",
                cc::tyname(c, AST_NODE(n)->ty));
        return cc::node_integer_new(c, cc::alignof_expression_build(c, n),
                                    c->t_size, loc);
    }
    case cc::KW___extension__:
        cc::next(c);
        return cc::cast_expression_parse(c);
    case cc::KW___real__:
    case cc::KW___real:
    case cc::KW___imag__:
    case cc::KW___imag: {
        bool im = kw == cc::KW___imag__ || kw == cc::KW___imag;

        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (AST_NODE_IS_ERROR(n))
            return n;
        if (cc::type_is_complex(c, AST_NODE(n)->ty))
            return cc::complex_part(c, n, im);
        n = cc::node_rvalue(c, n);
        if (!cc::type_is_arithmetic(c, AST_NODE(n)->ty))
            cc::report_error(c, loc, "invalid type '%s' to %s operator", "",
                             im ? "__imag" : "__real");
        if (im) /* of a real value: 0 (the operand still evaluated) */
            return cc::node_new_operands(
                c, cc::AST_NODE_COMMA,
                AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(n)->ty), loc, n,
                cc::lowering_zero(c, AST_NODE(n)->ty, loc));
        return n;
    }
    default:
        return cc::primary_postfix_parse(c, loc);
    }
}

static uint32_t unary(cc::Context *c)
{
    const pp::ptok *t = cc::tok(c);
    uint32_t b = t->loc, n;

    switch (t->kind) {
    case lex::LEX_TOKEN_PLUS_PLUS:
    case lex::LEX_TOKEN_MINUS_MINUS:
    case lex::LEX_TOKEN_AMPERSAND:
    case lex::LEX_TOKEN_STAR:
    case lex::LEX_TOKEN_PLUS:
    case lex::LEX_TOKEN_MINUS:
    case lex::LEX_TOKEN_TILDE:
    case lex::LEX_TOKEN_EXCLAMATION:
    case lex::LEX_TOKEN_AMPERSAND_AMPERSAND:
        n = cc::unary_operator_parse(c);
        break;
    case lex::LEX_TOKEN_IDENTIFIER:
        switch (cc::token_keyword(t)) {
        case cc::KW_sizeof:
        case cc::KW__Alignof:
        case cc::KW___alignof__:
        case cc::KW___alignof:
        case cc::KW___extension__:
        case cc::KW___real__:
        case cc::KW___real:
        case cc::KW___imag__:
        case cc::KW___imag:
            n = cc::unary_operator_parse(c);
            break;
        default:
            return cc::primary_postfix_parse(c, b);
        }
        break;
    default:
        return cc::primary_postfix_parse(c, b);
    }
    cc::node_span_set(c, n,
                      b); /* the whole unary expression, for diagnostics */
    return n;
}

static uint32_t explicit_cast_build(cc::Context *c, uint32_t n,
                                    cc::ast_qualified_type to, uint32_t loc)
{
    int k;
    uint32_t r;

    if (AST_NODE_IS_ERROR(n))
        return n;
    n = cc::conversion_decay(c, n);
    if (cc::type_is_void(c, to))
        return cc::cast_insert(c, n, AST_QUALIFIED_TYPE_UNQUALIFIED(to),
                               cc::AST_CAST_VOID);
    if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_UNION &&
        !cc::type_is_compatible(c, to, AST_NODE(n)->ty)) {
        if (!cc::conversion_is_union_target(c, to, n)) {
            pp::diag_span sp = cc::node_range(c, n);

            cc::report(c, "error", loc, &sp, 1, nullptr, 0,
                       "cast to union type from type '%s' not present in union",
                       cc::tyname(c, AST_NODE(n)->ty));
        }
        return cc::cast_insert(c, n, AST_QUALIFIED_TYPE_UNQUALIFIED(to),
                               cc::AST_CAST_UNION);
    }
    if (cc::type_is_bool_vector(c, to) &&
        cc::type_is_arithmetic(c, AST_NODE(n)->ty))
        return cc::conversion_apply(
            c, n, to); /* explicit scalar casts splat the converted boolean */
    if ((cc::type_is_bool_vector(c, to) ||
         cc::type_is_bool_vector(c, AST_NODE(n)->ty)) &&
        !cc::type_is_compatible(c, to, AST_NODE(n)->ty)) {
        cc::report_error(
            c, loc, "invalid conversion between vector type '%s' and type '%s'",
            cc::tyname(c, to), cc::tyname(c, AST_NODE(n)->ty));
        return cc::cast_insert(c, n, AST_QUALIFIED_TYPE_UNQUALIFIED(to),
                               cc::AST_CAST_NOP);
    }
    if (cc::type_is_vector(c, to) && cc::type_is_vector(c, AST_NODE(n)->ty) &&
        AST_TYPE(c, to)->size == AST_TYPE(c, AST_NODE(n)->ty)->size)
        return cc::cast_insert(c, n, AST_QUALIFIED_TYPE_UNQUALIFIED(to),
                               cc::AST_CAST_NOP);
    if (cc::type_is_vector(c, to) != cc::type_is_vector(c, AST_NODE(n)->ty) &&
        (cc::type_is_vector(c, to) || cc::type_is_scalar(c, to))) {
        /* GNU: a vector and a scalar of the same size reinterpret the bits */
        uint32_t from = cc::node_rvalue(c, n);

        if (cc::type_size(c, to) != cc::type_size(c, AST_NODE(from)->ty) ||
            (!cc::type_is_vector(c, to) && !cc::type_is_arithmetic(c, to) &&
             !cc::type_is_pointer(c, to))) {
            cc::ast_qualified_type vt = cc::type_is_vector(c, to)
                                            ? to
                                            : AST_NODE(n)->ty,
                                   st = cc::type_is_vector(c, to)
                                            ? AST_NODE(n)->ty
                                            : to;

            cc::report_error(c, loc,
                             "invalid conversion between vector type '%s' and "
                             "%s type '%s' of different size",
                             cc::tyname(c, vt),
                             cc::type_is_integer(c, st) ? "integer" : "scalar",
                             cc::tyname(c, st));
            return cc::cast_insert(
                c, from, AST_QUALIFIED_TYPE_UNQUALIFIED(to),
                cc::AST_CAST_NOP); /* the cast's type: no follow-on errors (no code is generated) */
        }
        return cc::cast_insert(c, from, AST_QUALIFIED_TYPE_UNQUALIFIED(to),
                               cc::type_is_vector(c, to)
                                   ? cc::AST_CAST_UNION
                                   : cc::AST_CAST_VECTOR_BITS);
    }
    if (cc::type_is_complex(c, to) ||
        (cc::type_is_complex(c, AST_NODE(n)->ty) &&
         cc::type_is_arithmetic(c, to))) {
        uint32_t r3;

        if (!cc::type_is_arithmetic(c, AST_NODE(n)->ty) &&
            !cc::type_is_complex(c, AST_NODE(n)->ty)) {
            cc::report_error(
                c, loc,
                "used type '%s' where arithmetic or pointer type is required",
                cc::tyname(c, AST_NODE(n)->ty));
            return n;
        }
        r3 = cc::conversion_apply(c, cc::node_rvalue(c, n),
                                  AST_QUALIFIED_TYPE_UNQUALIFIED(to));
        return r3;
    }
    if (!cc::type_is_scalar(c, to) &&
        !cc::type_is_compatible(c, to, AST_NODE(n)->ty)) {
        cc::report_error(
            c, loc,
            "used type '%s' where arithmetic or pointer type is required",
            cc::tyname(c, AST_NODE(n)->ty));
        return n;
    }
    if (cc::type_is_integer(c, AST_NODE(n)->ty))
        n = cc::node_rvalue(c, n);
    k = cc::conversion_cast_kind(c, AST_NODE(n)->ty,
                                 AST_QUALIFIED_TYPE_UNQUALIFIED(to), n);
    if (k < 0 && cc::type_is_scalar(c, to) &&
        !cc::type_is_scalar(c, AST_NODE(n)->ty)) {
        pp::diag_span r2 = cc::node_range(c, n);

        cc::report(
            c, "error", r2.b, &r2, 1, nullptr, 0,
            "operand of type '%s' where arithmetic or pointer type is required",
            cc::tyname(c, AST_NODE(n)->ty));
        n = cc::node_integer_new(c, 0, AST_QUALIFIED_TYPE_UNQUALIFIED(to), loc);
        AST_NODE(n)->flags |= cc::AST_NODE_FLAG_ERROR;
        return n;
    }
    if (k < 0) {
        cc::report_error(c, loc, "invalid cast");
        return n;
    }
    if (k == cc::AST_CAST_NULL_POINTER)
        k = cc::
            AST_CAST_INTEGER_TO_POINTER; /* keep (void *)0 recognisable as a cast */
    r = cc::cast_insert(c, n, AST_QUALIFIED_TYPE_UNQUALIFIED(to), k);
    AST_NODE(r)->loc = loc;
    return r;
}

/* Evaluate and capture only bounds introduced by this type-name. Typedef
   bounds already have their saved value from the declaration. A synthetic
   one-dimensional char array lets the existing VLA cache retain each bound. */
CC_PRIVATE uint32_t vla_bounds_capture(cc::Context *c,
                                       cc::ast_qualified_type ty,
                                       uint32_t first, uint32_t value,
                                       uint32_t loc)
{
    uint32_t effects = 0;

    for (cc::ast_qualified_type t = ty;
         cc::type_is_pointer(c, t) || cc::type_is_array(c, t);
         t = AST_TYPE(c, t)->base) {
        const cc::ctype *a = AST_TYPE(c, t);
        if (a->kind == cc::AST_TYPE_ARRAY &&
            (a->flags & cc::AST_TYPE_FLAG_VLA) && a->n >= first && a->n) {
            uint32_t bound = a->n;
            cc::ast_qualified_type bt =
                cc::type_vla(c, cc::type_basic(cc::AST_TYPE_CHAR), bound);
            uint32_t fix =
                cc::node_new(c, cc::AST_NODE_SIZEOF_VLA, c->t_size, loc);

            AST_NODE(fix)->a = bound;
            AST_NODE(fix)->b = bt;
            AST_NODE(fix)->aux =
                1; /* capture the bound before reading the cached size */
            if (effects) {
                effects = cc::node_new_operands(c, cc::AST_NODE_COMMA,
                                                c->t_size, loc, effects, fix);
            } else {
                effects = fix;
            }
        }
    }
    if (!effects)
        return value;
    if (AST_NODE(value)->flags & cc::AST_NODE_FLAG_LVALUE) {
        /* Sequence through the address so a compound literal stays an lvalue,
		   including when a later postfix operator modifies it. */
        cc::ast_qualified_type vt = AST_NODE(value)->ty,
                               pt = cc::type_pointer(c, vt);
        uint32_t address =
            cc::node_new_operands(c, cc::AST_NODE_ADDRESS, pt, loc, value, 0);
        uint32_t sequence = cc::node_new_operands(c, cc::AST_NODE_COMMA, pt,
                                                  loc, effects, address);
        uint32_t result = cc::node_new_operands(c, cc::AST_NODE_DEREFERENCE, vt,
                                                loc, sequence, 0);

        AST_NODE(result)->flags = AST_NODE(value)->flags;
        return result;
    }
    return cc::node_new_operands(c, cc::AST_NODE_COMMA, AST_NODE(value)->ty,
                                 loc, effects, value);
}

/* (type-name) cast-expression or compound literal; '(' (at loc) is consumed */
static __attribute__((noinline)) uint32_t
cast_parenthesized_parse(cc::Context *c, uint32_t loc)
{
    {
        uint32_t n, first_bound = c->nnode;
        int e0 = c->errors;
        cc::ast_qualified_type ty;
        bool bad;

        ty = cc::type_name_parse(c);
        bad = c->errors !=
              e0; /* the type had its error: clang's invalid cast, silent */
        cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_PAREN, loc);
        if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE)) { /* compound literal */
            uint32_t init, s;
            bool st = !c->fn;

            init = cc::initializer_parse(c, &ty, st);
            s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, ty, loc);
            c->syms[s].body = init;
            if (st) {
                c->syms[s].sc = cc::AST_STORAGE_STATIC;
            } else {
                c->syms[s].sc = cc::AST_STORAGE_AUTO;
            }
            if (st)
                c->syms[s].flags |=
                    cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_DEFINED;
            n = cc::node_new_operands(c, cc::AST_NODE_COMPOUND_LITERAL, ty, loc,
                                      init, s);
            AST_NODE(n)->flags = cc::AST_NODE_FLAG_LVALUE;
            return cc::postfix_parse(
                c, cc::vla_bounds_capture(c, ty, first_bound, n, loc));
        }
        {
            uint32_t td = c->tn_tdef, r;

            n = cc::cast_expression_parse(c);
            if (unlikely(bad))
                return cc::node_error_new(c, loc);
            r = cc::explicit_cast_build(c, n, ty, loc);
            /* an explicit cast to a typedef in a body: its name on the node's free b (-Wformat) */
            if (td && c->fn && r != n && AST_NODE(r)->op == cc::AST_NODE_CAST &&
                !AST_NODE(r)->b)
                AST_NODE(r)->b = td;
            return cc::vla_bounds_capture(c, ty, first_bound, r, loc);
        }
    }
}

/* clang: "(doubl)x", a typo of a type keyword in parentheses before an operand,
   is reported with the keyword and parsed as a cast; '(' is consumed */
static bool cast_is_parenthesized_type_typo(cc::Context *c)
{
    pp::ptok *t = cc::tok(c);
    uint32_t kw;
    int k;

    if (t->kind != lex::LEX_TOKEN_IDENTIFIER || cc::token_keyword(t) ||
        cc::symbol_lookup(c, t->id) ||
        cc::token_peek(c, 1)->kind != lex::LEX_TOKEN_RIGHT_PAREN)
        return false; /* declared: no peek */
    k = cc::token_peek(c, 2)->kind;
    if (k != lex::LEX_TOKEN_IDENTIFIER && k != lex::LEX_TOKEN_NUMBER &&
        k != lex::LEX_TOKEN_CHARACTER && k != lex::LEX_TOKEN_LEFT_PAREN)
        return false;
    t = cc::tok(c);
    if (!(kw = cc::typo_keyword_find(c, t->id, cc::CC_TYPO_KEYWORDS_TYPE)) ||
        !(cc::keyword_class[cc::keyword_map[kw]] &
          cc::CC_KEYWORD_CLASS_STARTS_TYPE))
        return false;
    cc::undeclared_report(c, "use of undeclared identifier", t->id, t->loc,
                          true, cc::CC_TYPO_KEYWORDS_TYPE, &kw);
    cc::tok(c)->id = kw;
    return true;
}

CC_PRIVATE uint32_t cast_expression_parse(cc::Context *c)
{
    uint32_t b = cc::tok(c)->loc, n;

    if (port::
            stack_guard_low()) /* every nested expression comes through here */
        cc::report_fatal(c, b, "expression nested too deeply");

    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) {
        /* consumed first: no lookahead token to shift out later */
        cc::next(c);
        if (cc::token_is_type_start(c, cc::tok(c)) ||
            cc::cast_is_parenthesized_type_typo(c))
            n = cc::cast_parenthesized_parse(c, b);
        else
            n = cc::postfix_parse(c, cc::parenthesized_parse(c, b));
    } else {
        return unary(c);
    }
    cc::node_span_set(c, n, b); /* the whole cast expression, for diagnostics */
    return n;
}

static int binary_precedence(int k)
{
    switch (k) {
    case lex::LEX_TOKEN_STAR:
    case lex::LEX_TOKEN_SLASH:
    case lex::LEX_TOKEN_PERCENT:
        return 10;
    case lex::LEX_TOKEN_PLUS:
    case lex::LEX_TOKEN_MINUS:
        return 9;
    case lex::LEX_TOKEN_LESS_LESS:
    case lex::LEX_TOKEN_GREATER_GREATER:
        return 8;
    case lex::LEX_TOKEN_LESS:
    case lex::LEX_TOKEN_LESS_EQUAL:
    case lex::LEX_TOKEN_GREATER:
    case lex::LEX_TOKEN_GREATER_EQUAL:
        return 7;
    case lex::LEX_TOKEN_EQUAL_EQUAL:
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        return 6;
    case lex::LEX_TOKEN_AMPERSAND:
        return 5;
    case lex::LEX_TOKEN_CARET:
        return 4;
    case lex::LEX_TOKEN_PIPE:
        return 3;
    case lex::LEX_TOKEN_AMPERSAND_AMPERSAND:
        return 2;
    case lex::LEX_TOKEN_PIPE_PIPE:
        return 1;
    default:
        return 0;
    }
}

static inline void binary_self_compare_check(cc::Context *c, int op, uint32_t l,
                                             uint32_t r, uint32_t loc)
{
    if (cc::type_is_float(c, AST_NODE(l)->ty) ||
        cc::type_is_float(c, AST_NODE(r)->ty) ||
        !cc::expression_is_same_reference(c, l, r, 0))
        return;
    cc::expression_self_compare_warn(c, op, l, r, loc);
}

static inline void binary_pointer_compare_check(cc::Context *c, int op,
                                                uint32_t l, uint32_t r)
{
    if (op != lex::LEX_TOKEN_EQUAL_EQUAL &&
        op != lex::LEX_TOKEN_EXCLAMATION_EQUAL)
        return;
    if (cc::expression_is_null_pointer_constant(c, r) &&
        !cc::expression_is_null_pointer_constant(c, l))
        cc::expression_null_compare_warn(c, op, l, r);
    else if (cc::expression_is_null_pointer_constant(c, l) &&
             !cc::expression_is_null_pointer_constant(c, r))
        cc::expression_null_compare_warn(c, op, r, l);
}

static inline void binary_range_compare_check(cc::Context *c, uint32_t n,
                                              uint32_t loc)
{
    const cc::node *x = AST_NODE(n);
    cc::Value v;

    if (x->op != cc::AST_NODE_BINARY ||
        !cc::type_is_integer(c, AST_NODE(x->a)->ty) ||
        !cc::type_is_integer(c, AST_NODE(x->b)->ty))
        return;
    { /* cheap first: an operand narrower than the comparison (or bool) */
        uint64_t cw = cc::type_size(c, AST_NODE(x->a)->ty);
        cc::ast_qualified_type
            ta = AST_NODE(cc::node_without_implicit(c, x->a))->ty,
            tb = AST_NODE(cc::node_without_implicit(c, x->b))->ty;
        bool na = cc::type_is_integer(c, ta) &&
                  (cc::type_size(c, ta) < cw ||
                   AST_TYPE_KIND(c, ta) == cc::AST_TYPE_BOOL);
        bool nb = cc::type_is_integer(c, tb) &&
                  (cc::type_size(c, tb) < cw ||
                   AST_TYPE_KIND(c, tb) == cc::AST_TYPE_BOOL);

        if (likely(!na && !nb))
            return;
        if (na && cc::eval(c, x->b, &v) && v.kind == cc::CC_VALUE_INTEGER)
            cc::expression_range_compare_warn(c, n, 1, loc);
        else if (nb && cc::eval(c, x->a, &v) && v.kind == cc::CC_VALUE_INTEGER)
            cc::expression_range_compare_warn(c, n, 0, loc);
    }
}

static uint32_t binary_parse(cc::Context *c, int minp);

static __attribute__((noinline)) uint32_t binary_operators_parse(cc::Context *c,
                                                                 int minp,
                                                                 uint32_t l,
                                                                 uint32_t b)
{
    for (;;) {
        int op = cc::tok(c)->kind, p = cc::binary_precedence(op);
        uint32_t loc, r;

        if (!p || p < minp)
            return l;
        bool mac = cc::tok(c)->flags & pp::PP_TOKEN_FLAG_FROM_MACRO;

        loc = cc::tok(c)->loc;
        cc::next(c);
        {
            /* 0 && r, 1 || r: r is not evaluated (no runtime-behaviour warnings) */
            cc::Value cv;
            bool dead = (op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND ||
                         op == lex::LEX_TOKEN_PIPE_PIPE) &&
                        cc::eval(c, l, &cv) &&
                        cv.kind == cc::CC_VALUE_INTEGER &&
                        (cv.i != 0) == (op == lex::LEX_TOKEN_PIPE_PIPE);

            bool lg = op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND ||
                      op == lex::LEX_TOKEN_PIPE_PIPE;

            c->dead += dead;
            c->cnd +=
                lg; /* (a conditional branch: -Wsometimes-uninitialized's filter) */
            r = cc::binary_parse(c, p + 1);
            c->cnd -= lg;
            c->dead -= dead;
        }
        if (unlikely(AST_NODE_IS_ERROR(l) || AST_NODE_IS_ERROR(r))) {
            l = cc::node_error_new(c, loc);
            if (mac)
                AST_NODE(l)->flags |= cc::AST_NODE_FLAG_FROM_MACRO;
            cc::node_span_set(c, l, b);
        } else {
            uint32_t l0 = l;

            if ((op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND ||
                 op == lex::LEX_TOKEN_PIPE_PIPE) &&
                !mac)
                cc::expression_logical_constant_check(c, op, l, r, loc);
            else if (lex::token_is_comparison(op) && !mac) {
                cc::binary_self_compare_check(c, op, l, r, loc);
                if (unlikely(cc::type_is_pointer(c, AST_NODE(l)->ty) ||
                             cc::type_is_pointer(c, AST_NODE(r)->ty) ||
                             cc::type_is_array(c, AST_NODE(l)->ty) ||
                             cc::type_is_array(c, AST_NODE(r)->ty) ||
                             cc::type_is_function(c, AST_NODE(l)->ty) ||
                             cc::type_is_function(c, AST_NODE(r)->ty)))
                    cc::binary_pointer_compare_check(c, op, l, r);
            }
            cc::expression_runtime_warn(c, op, l, r, loc);
            l = cc::bitint_node_fold(c, cc::binary_build(c, op, l, r, loc));
            if (mac)
                AST_NODE(l)->flags |= cc::AST_NODE_FLAG_FROM_MACRO;
            cc::node_span_set(c, l, b);
            if (lex::token_is_comparison(op) && !mac &&
                !cc::report_runtime_is_quiet(c))
                cc::binary_range_compare_check(c, l, loc);
            if (op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_MINUS ||
                op == lex::LEX_TOKEN_STAR)
                cc::expression_overflow_warn(c, op, l, loc, l0, r);
            else if ((AST_NODE(l0)->flags | AST_NODE(r)->flags) &
                     cc::AST_NODE_FLAG_OVERFLOW_REPORTED)
                AST_NODE(l)->flags |= cc::AST_NODE_FLAG_OVERFLOW_REPORTED;
        }
    }
}

static uint32_t binary_parse(cc::Context *c, int minp)
{
    uint32_t b = cc::tok(c)->loc, l = cc::cast_expression_parse(c);
    int p = cc::binary_precedence(cc::tok(c)->kind);

    if (likely(!p || p < minp))
        return l;
    return cc::binary_operators_parse(c, minp, l, b);
}

static __attribute__((noinline)) uint32_t conditional_rest_parse(cc::Context *c,
                                                                 uint32_t cnd)
{
    {
        uint32_t loc = cc::tok(c)->loc, a = 0, b;

        cc::Value cv;
        int k;

        cc::next(c);
        if (!cc::type_is_bool_vector(c, AST_NODE(cnd)->ty))
            cnd = cc::condition_scalar(c, cc::conversion_decay(c, cnd),
                                       "conditional");
        if (cc::eval(c, cnd, &cv) && cv.kind == cc::CC_VALUE_INTEGER) {
            k = static_cast<int>(cv.i != 0);
        } else {
            k = -1;
        }
        c->dead += k == 0;
        c->cnd++;
        if (!cc::token_is(c, lex::LEX_TOKEN_COLON))
            a = cc::expr(c);
        else
            CC_REPORT_EXTENSION_MICROSOFT(
                c, ":", "gnu-conditional-omitted-operand",
                cc::warning_group_gnu, cc::tok(c)->loc,
                "use of GNU ?: conditional expression extension, omitting "
                "middle operand");
        c->dead -= k == 0;
        cc::token_expect(c, lex::LEX_TOKEN_COLON, "':'");
        c->dead += k == 1;
        b = cc::conditional_parse(c);
        c->cnd--;
        c->dead -= k == 1;
        if (AST_NODE_IS_ERROR(cnd) || (a && AST_NODE_IS_ERROR(a)) ||
            AST_NODE_IS_ERROR(b))
            return cc::node_error_new(c, loc);
        return cc::conditional_build(c, cnd, a, b, loc);
    }
}

CC_PRIVATE uint32_t conditional_parse(cc::Context *c)
{
    uint32_t cnd = cc::binary_parse(c, 1);

    if (likely(!cc::token_is(c, lex::LEX_TOKEN_QUESTION)))
        return cnd;
    {
        uint32_t b = cc::node_range(c, cnd).b,
                 n = cc::conditional_rest_parse(c, cnd);

        cc::node_span_set(c, n, b); /* (clang: a ?: from its condition) */
        return n;
    }
}

static int assignment_operator(int k)
{
    switch (k) {
    case lex::LEX_TOKEN_EQUAL:
        return -1;
    case lex::LEX_TOKEN_STAR_EQUAL:
        return lex::LEX_TOKEN_STAR;
    case lex::LEX_TOKEN_SLASH_EQUAL:
        return lex::LEX_TOKEN_SLASH;
    case lex::LEX_TOKEN_PERCENT_EQUAL:
        return lex::LEX_TOKEN_PERCENT;
    case lex::LEX_TOKEN_PLUS_EQUAL:
        return lex::LEX_TOKEN_PLUS;
    case lex::LEX_TOKEN_MINUS_EQUAL:
        return lex::LEX_TOKEN_MINUS;
    case lex::LEX_TOKEN_LESS_LESS_EQUAL:
        return lex::LEX_TOKEN_LESS_LESS;
    case lex::LEX_TOKEN_GREATER_GREATER_EQUAL:
        return lex::LEX_TOKEN_GREATER_GREATER;
    case lex::LEX_TOKEN_AMPERSAND_EQUAL:
        return lex::LEX_TOKEN_AMPERSAND;
    case lex::LEX_TOKEN_CARET_EQUAL:
        return lex::LEX_TOKEN_CARET;
    case lex::LEX_TOKEN_PIPE_EQUAL:
        return lex::LEX_TOKEN_PIPE;
    default:
        return 0;
    }
}

static __attribute__((noinline)) uint32_t assignment_rest_parse(cc::Context *c,
                                                                uint32_t l,
                                                                int op)
{
    uint32_t loc = cc::tok(c)->loc, r;
    bool mac = cc::tok(c)->flags & pp::PP_TOKEN_FLAG_FROM_MACRO;

    cc::next(c);
    {
        uint32_t pend = c->uv_asg;

        c->uv_asg = 0;
        r = cc::assignment_parse(c);
        if (unlikely(pend)) {
            c->syms[pend].flags &= static_cast<uint32_t>(
                ~cc::
                    AST_SYMBOL_FLAG_UNINITIALIZED_PENDING); /* (after the right side: "z = z + 1" reads z first) */
            c->uv_asg = 0;
        }
    }
    if (AST_NODE_IS_ERROR(l) || AST_NODE_IS_ERROR(r))
        return cc::node_error_new(c, loc);
    if (op < 0 && !mac &&
        !(c->prevflags &
          pp::PP_TOKEN_FLAG_FROM_MACRO)) /* (the right side's last token) */
        cc::expression_self_assign_warn(c, l, r, loc);
    int selected;
    if (op < 0) {
        selected = 0;
    } else {
        selected = op;
    }
    r = cc::assignment_build(c, selected, l, r, loc);
    if (mac)
        AST_NODE(r)->flags |= cc::AST_NODE_FLAG_FROM_MACRO;
    return r;
}

CC_PRIVATE uint32_t assignment_parse(cc::Context *c)
{
    uint32_t l = cc::conditional_parse(c);
    int op = cc::assignment_operator(cc::tok(c)->kind);

    if (likely(!op))
        return l;
    return cc::assignment_rest_parse(c, l, op);
}

static __attribute__((noinline)) uint32_t comma_rest_parse(cc::Context *c,
                                                           uint32_t l)
{
    while (cc::token_is(c, lex::LEX_TOKEN_COMMA) &&
           !cc::token_is_not_expression_start(c, cc::token_peek(c, 1))) {
        uint32_t loc = cc::tok(c)->loc, r;

        cc::next(c);
        r = cc::assignment_parse(c);
        if (unlikely(AST_NODE_IS_ERROR(l) || AST_NODE_IS_ERROR(r))) {
            l = cc::node_error_new(c, loc);
            continue;
        }
        cc::unused_value_check(c, l, true);
        cc::unused_set_only_check(
            c, l); /* (a discarded value: clang's IgnoredValueConversions) */
        l = cc::node_new_operands(c, cc::AST_NODE_COMMA,
                                  AST_QUALIFIED_TYPE_UNQUALIFIED(
                                      AST_NODE(cc::conversion_decay(c, r))->ty),
                                  loc, l, cc::conversion_decay(c, r));
    }
    return l;
}

CC_PRIVATE uint32_t expr(cc::Context *c)
{
    uint32_t l = cc::assignment_parse(c);

    if (likely(!cc::token_is(c, lex::LEX_TOKEN_COMMA)))
        return l;
    return cc::comma_rest_parse(c, l);
}

/* a constant expression as an int (array sizes, widths, enum values, cases) */
CC_PRIVATE bool constant_expression_parse(cc::Context *c, i128 *v, uint32_t *np)
{
    uint32_t n;

    c->cexpr++;
    n = cc::node_rvalue(c, cc::conditional_parse(c));
    c->cexpr--;
    if (np)
        *np = n;
    cc::Value wide;
    if (cc::type_is_bitint(c, AST_NODE(n)->ty) &&
        cc::constant_eval(c, n, &wide) && wide.kind == cc::CC_VALUE_BITINT) {
        if (wide.ice && cc::bitint_conversion_is_exact(
                            c, &wide, AST_NODE(n)->ty,
                            cc::type_basic(cc::AST_TYPE_INT128))) {
            *v = wide.i;
            return true;
        }
        cc::report_error(c, AST_NODE(n)->loc,
                         "wide integer constant is not representable in this "
                         "128-bit constant-expression context");
        *v = 0;
        return false;
    }
    if (!cc::constant_integer(c, n, v)) {
        cc::report_error(c, AST_NODE(n)->loc,
                         "expression is not an integer constant expression");
        *v = 0;
        return false;
    }
    return true;
}

} // namespace cc
