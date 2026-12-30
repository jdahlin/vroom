/* vcc front end: expression parsers: unary, cast, binary, conditional, assignment, comma, sizeof */
module;

#include <array>
#include <stdint.h>
#include "common/attributes.h"
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- expressions: unary, cast, binary ---------------- */

/* r: the operand's range for a diagnostic; e (if any) gives it, else r.e is its last token's start */
static uint32_t sizeof_type_build(cc::Context *c, cc::AstQualifiedType t,
                                  uint32_t loc, uint32_t e, diag::Span r)
{
    int k = cc::type_kind(c, t);

    if (k == cc::AstTypeSveBuiltin) {
        cc::report_error(
            c, loc, "invalid application of 'sizeof' to sizeless type '%s'",
            cc::tyname(c, t));
        return cc::node_integer_new(c, 0, c->t_size, loc);
    }
    if (k == cc::AstTypeArray &&
        (cc::type_at(c, t)->flags & cc::AstTypeFlagVla)) {
        uint32_t n = cc::node_new(c, cc::AstNodeSizeofVla, c->t_size, loc);

        cc::node_at(c, n)->a = e;
        cc::node_at(c, n)->b = t;
        return n;
    }
    if (k == cc::AstTypeVoid || k == cc::AstTypeFunction) {
        cc::report_extension(cc::at_token(c, "sizeof"), "pointer-arith",
                             cc::warning_group_pedantic, loc,
                             "invalid application of 'sizeof' to a %s type",
                             k == cc::AstTypeVoid ? "void" : "function");
        return cc::node_integer_new(c, 1, c->t_size, loc);
    }
    if (!cc::type_complete(c, t)) {
        r = e ? cc::node_range(c, e)
              : VCC_LITERAL(diag::Span, r.b, pp::token_end_find(c->p, r.e));
        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "invalid application of 'sizeof' to an incomplete type '%s'",
                   cc::tyname(c, t));
        if (cc::type_is_record(c, t) || k == cc::AstTypeEnum)
            cc::report_note(c, c->types.tags[cc::type_at(c, t)->aux].loc,
                            "forward declaration of '%s'", cc::tyname(c, t));
    }
    return cc::node_integer_new(c, static_cast<I128>(cc::type_size(c, t)),
                                c->t_size, loc);
}

/* _Countof's value for the array type t (C2y 6.5.4.5): an integer constant
   where the outermost bound is one, else a size_t; e: its operand, or 0 */
static uint32_t countof_build(cc::Context *c, cc::AstQualifiedType t,
                              uint32_t loc, uint32_t e, diag::Span r)
{
    uint32_t at = loc;
    if (e) {
        r = cc::node_range(c, e);
        at = r.b;
    }
    if (cc::type_kind(c, t) == cc::AstTypeFunction) {
        cc::report(c, "error", at, &r, 1, nullptr, 0,
                   "invalid application of '_Countof' to a function type");
        return cc::node_integer_new(c, 1, c->t_size, loc);
    }
    if (!cc::type_is_array(c, t)) {
        cc::report_error(
            c, at,
            "'_Countof' requires an argument of array type; '%s' invalid",
            cc::tyname(c, t));
        return cc::node_integer_new(c, 1, c->t_size, loc);
    }
    if (!cc::type_complete(c, t)) {
        if (!e)
            r.e = pp::token_end_find(c->p, r.e);
        cc::report(
            c, "error", at, &r, 1, nullptr, 0,
            "invalid application of '_Countof' to an incomplete type '%s'",
            cc::tyname(c, t));
        return cc::node_integer_new(c, 1, c->t_size, loc);
    }
    const cc::Ctype *array = cc::type_at(c, t);
    if (!(array->flags & cc::AstTypeFlagVla))
        return cc::node_integer_new(
            c, static_cast<I128>(cc::type_array_length(c, t)), c->t_size, loc);
    uint32_t bound = array->n;
    if (bound && cc::node_at(c, bound)->op == cc::AstNodeNumber)
        return cc::node_integer_new(c, c->ipool[cc::node_at(c, bound)->a],
                                    c->t_size, loc);
    /* the bytes of char[bound]; a variable's bound is the one it was declared
       with, and has no value to compute */
    if (e && cc::node_at(c, e)->op == cc::AstNodeVariable)
        e = 0;
    return cc::node_new_operands(
        c, cc::AstNodeSizeofVla, c->t_size, loc, e,
        cc::type_vla(c, cc::type_basic(cc::AstTypeChar), bound));
}

static uint32_t alignof_expression_build(cc::Context *c, uint32_t e)
{
    const cc::Node *x = cc::node_at(c, e);
    uint32_t a = cc::type_alignment(c, x->ty);

    if (x->op == cc::AstNodeMember)
        return c->types.tags[x->b].f[x->c].align;
    if (x->op == cc::AstNodeVariable && c->syms[x->a].align > a)
        a = c->syms[x->a].align;
    if (cc::type_is_array(c, x->ty)) {
        cc::AstQualifiedType t = x->ty;

        while (cc::type_is_array(c, t))
            t = cc::type_at(c, t)->base;
        common::keep_max(a, cc::type_alignment(c, t));
    }
    return a;
}

static uint32_t unary(cc::Context *c);

/* the operand of sizeof/_Alignof: "( type-name )" gives UINT32_MAX, *ty and its
   span in *r (if r), anything else the (unevaluated) unary expression; '(' is
   consumed before looking at the type */
static uint32_t sizeof_operand_parse(cc::Context *c, cc::AstQualifiedType *ty,
                                     diag::Span *r)
{
    uint32_t n = 0;

    if (cc::token_is(c, lex::LexTokenLeftParen)) {
        uint32_t ploc = cc::tok(c)->loc;

        cc::next(c);
        if (cc::token_is_type_start(c, cc::tok(c))) {
            *ty = cc::type_name_parse(c);
            cc::token_expect_match(c, lex::LexTokenRightParen, ploc);
            if (r)
                *r = VCC_LITERAL(
                    diag::Span, ploc,
                    c->previous
                        .loc); /* resolved by cc_sizeof_type_build if needed */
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

/* the rest of sizeof (ty){...}'s operand, at its '{' */
static uint32_t sizeof_compound_literal_parse(cc::Context *c,
                                              cc::AstQualifiedType ty,
                                              uint32_t loc)
{
    uint32_t init = cc::initializer_parse(c, &ty, !c->fn);
    uint32_t s = cc::symbol_new(c, cc::AstSymbolVariable, 0, ty, loc);
    uint32_t literal =
        cc::node_new_operands(c, cc::AstNodeCompoundLiteral, ty, loc, init, s);
    cc::node_at(c, literal)->flags = cc::AstNodeFlagLvalue;
    return cc::postfix_parse(c, literal);
}

static VNOINLINE uint32_t unary_operator_parse(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    uint32_t loc = t->loc, n = 0;
    int kw = cc::token_keyword(t);

    switch (t->kind) {
    case lex::LexTokenPlusPlus:
    case lex::LexTokenMinusMinus: {
        int op = 0;
        if (t->kind == lex::LexTokenPlusPlus) {
            op = cc::AstNodePreIncrement;
        } else {
            op = cc::AstNodePreDecrement;
        }

        cc::next(c);
        /* Parenthesized type-names may begin an lvalue compound literal. */
        n = cc::cast_expression_parse(c);
        if (cc::node_is_error(c, n))
            return n;
        cc::node_require_lvalue(c, n, t->loc);
        if (cc::type_is_complex(c, cc::node_at(c, n)->ty))
            return cc::complex_increment(c, n, op, loc);
        if ((cc::type_at(c, cc::node_at(c, n)->ty)->flags &
             cc::AstTypeFlagAtomic) &&
            cc::atomic_wide_type_is_wide(c, cc::node_at(c, n)->ty)) {
            int selected = 0;
            if (op == cc::AstNodePreIncrement) {
                selected = lex::LexTokenPlus;
            } else {
                selected = lex::LexTokenMinus;
            }
            return cc::atomic_wide_assignment_build(c, n, 0, selected, false,
                                                    loc);
        }
        cc::node_require_scalar(c, n, "increment");
        if (cc::type_is_pointer(c, cc::node_at(c, n)->ty) &&
            cc::type_kind(c, cc::type_at(c, cc::node_at(c, n)->ty)->base) ==
                cc::AstTypeSveBuiltin)
            cc::report_error(
                c, loc, "arithmetic on a pointer to sizeless type '%s'",
                cc::tyname(c, cc::type_at(c, cc::node_at(c, n)->ty)->base));
        {
            uint32_t r =
                cc::node_new(c, op,
                             cc::ast_type_unqualified(
                                 cc::type_unatomic(c, cc::node_at(c, n)->ty)),
                             loc);

            cc::node_at(c, r)->a = n;
            return r;
        }
    }
    case lex::LexTokenAmpersand:
        cc::next(c);
        c->after_amp = cc::token_is(c, lex::LexTokenStar);
        n = cc::cast_expression_parse(c);
        if (cc::node_is_error(c, n))
            return n;
        cc::array_bounds_warn(c, n, true);
        return cc::address_of_build(
            c, n, loc); /* (cc_address_of_build: &r of a register variable) */
    case lex::LexTokenStar: {
        bool amp = c->after_amp;

        c->after_amp = false;
        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (cc::type_kind(c, cc::node_at(c, n)->ty) == cc::AstTypeFunction ||
            cc::node_is_error(c, n))
            return n;
        n = cc::dereference_build(c, n, loc);
        if (!amp && !c->unevaluated &&
            cc::node_at(c, n)->op == cc::AstNodeDereference &&
            cc::type_kind(c, cc::node_at(c, n)->ty) == cc::AstTypeVoid) {
            diag::Span r = cc::node_range(c, cc::node_at(c, n)->a);

            cc::report_warning(
                c, "void-ptr-dereference", true, nullptr, loc, &r, 1, nullptr,
                0, "ISO C does not allow indirection on operand of type '%s'",
                cc::tyname(c, cc::node_at(c, cc::node_at(c, n)->a)->ty));
        }
        return n;
    }
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
    case lex::LexTokenTilde: {
        int op = t->kind;

        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (cc::node_is_error(c, n))
            return n;
        n = cc::node_rvalue(c, n);
        if (cc::type_is_complex(c, cc::node_at(c, n)->ty))
            return cc::complex_unary(c, op, n, loc);
        if (cc::type_is_vector(c, cc::node_at(c, n)->ty)
                ? op == lex::LexTokenTilde &&
                      !cc::type_is_integer(
                          c, cc::type_at(c, cc::node_at(c, n)->ty)->base)
                : !cc::type_is_arithmetic(c, cc::node_at(c, n)->ty) ||
                      (op == lex::LexTokenTilde &&
                       !cc::type_is_integer(c, cc::node_at(c, n)->ty))) {
            diag::Span r = cc::node_range(c, n);

            cc::report(c, "error", loc, &r, 1, nullptr, 0,
                       "invalid argument type '%s' to unary expression",
                       cc::tyname(c, cc::node_at(c, n)->ty));
            return cc::node_error_new(c, loc);
        }
        {
            uint32_t r =
                cc::node_new(c, cc::AstNodeUnary, cc::node_at(c, n)->ty, loc);

            cc::node_at(c, r)->aux = static_cast<uint16_t>(op);
            cc::node_at(c, r)->a = n;
            if (op == lex::LexTokenMinus) {
                cc::node_span_set(c, r, loc);
                cc::expression_overflow_warn(c, op, r, loc, n, 0);
            }
            return cc::bitint_node_fold(c, r);
        }
    }
    case lex::LexTokenExclamation: {
        uint32_t r = 0;

        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (cc::node_is_error(c, n))
            return n;
        if (cc::type_is_bool_vector(c, cc::node_at(c, n)->ty)) {
            r = cc::node_new(c, cc::AstNodeUnary,
                             cc::ast_type_unqualified(cc::node_at(c, n)->ty),
                             loc);
            cc::node_at(c, r)->aux = lex::LexTokenTilde,
                           cc::node_at(c, r)->a = cc::node_rvalue(c, n);
            return r;
        }
        n = cc::condition_scalar(c, cc::node_rvalue(c, n), "'!'");
        r = cc::node_new(c, cc::AstNodeUnary, cc::type_basic(cc::AstTypeInt),
                         loc);
        cc::node_at(c, r)->aux = lex::LexTokenExclamation;
        cc::node_at(c, r)->a = n;
        return cc::bitint_node_fold(c, r);
    }
    case lex::LexTokenAmpersandAmpersand: { /* &&label */
        uint32_t r = 0;

        cc::next(c);
        if (!cc::token_is(c, lex::LexTokenIdentifier))
            cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
        cc::report_extension(cc::at_token(c, "&&"), "gnu-label-as-value",
                             cc::warning_group_gnu, loc,
                             "use of GNU address-of-label extension");
        r = cc::node_new(c, cc::AstNodeLabelAddress,
                         cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid)),
                         loc);
        cc::node_at(c, r)->a =
            cc::label_reference(c, cc::tok(c)->id, cc::tok(c)->loc);
        c->labels[cc::node_at(c, r)->a].addr_taken = 1;
        cc::next(c);
        return r;
    }
    default:
        break;
    }
    switch (kw) {
    case cc::KW_sizeof: {
        cc::AstQualifiedType ty = 0;
        diag::Span r{};

        cc::next(c);
        n = cc::sizeof_operand_parse(c, &ty, &r);
        if (n == UINT32_MAX) {
            if (cc::token_is(c, lex::LexTokenLeftBrace)) {
                n = cc::sizeof_compound_literal_parse(c, ty, loc);
                return cc::sizeof_type_build(c, cc::node_at(c, n)->ty, loc, n,
                                             VCC_LITERAL(diag::Span, 0, 0));
            }
            return cc::sizeof_type_build(c, ty, loc, 0, r);
        }
        if (cc::node_bitfield(c, n))
            cc::report_error(c, loc,
                             "invalid application of 'sizeof' to bit-field");
        return cc::sizeof_type_build(c, cc::node_at(c, n)->ty, loc, n,
                                     VCC_LITERAL(diag::Span, 0, 0));
    }
    case cc::KW__Countof: {
        static constexpr auto groups =
            std::to_array<const char *>({"pedantic", nullptr});
        cc::AstQualifiedType ty = 0;
        diag::Span r = {};

        if (!c->o->c2y)
            cc::report_extension(cc::at_token(c, "_Countof"), "c2y-extensions",
                                 groups.data(), loc,
                                 "'_Countof' is a C2y extension");
        cc::next(c);
        n = cc::sizeof_operand_parse(c, &ty, &r);
        if (n != UINT32_MAX)
            return cc::countof_build(c, cc::node_at(c, n)->ty, loc, n,
                                     VCC_LITERAL(diag::Span, 0, 0));
        if (!cc::token_is(c, lex::LexTokenLeftBrace))
            return cc::countof_build(c, ty, loc, 0, r);
        n = cc::sizeof_compound_literal_parse(c, ty, loc);
        return cc::countof_build(c, cc::node_at(c, n)->ty, loc, n,
                                 VCC_LITERAL(diag::Span, 0, 0));
    }
    case cc::KW__Alignof:
    case cc::KW___alignof__:
    case cc::KW___alignof: {
        cc::AstQualifiedType ty = 0;

        cc::next(c);
        n = cc::sizeof_operand_parse(c, &ty, nullptr);
        if (n == UINT32_MAX) {
            while (cc::type_is_array(c, ty))
                ty = cc::type_at(c, ty)->base;
            if (cc::type_kind(c, ty) == cc::AstTypeVoid ||
                cc::type_kind(c, ty) == cc::AstTypeFunction)
                cc::report_extension(
                    c, "pointer-arith", cc::warning_group_pedantic, loc,
                    "invalid application of 'alignof' to a %s type",
                    cc::type_kind(c, ty) == cc::AstTypeVoid ? "void"
                                                            : "function");
            if (cc::type_kind(c, ty) == cc::AstTypeSveBuiltin)
                cc::report_error(
                    c, loc,
                    "invalid application of 'alignof' to sizeless type '%s'",
                    cc::tyname(c, ty));
            return cc::node_integer_new(c, cc::type_alignment(c, ty), c->t_size,
                                        loc);
        }
        if (cc::type_kind(c, cc::node_at(c, n)->ty) == cc::AstTypeSveBuiltin)
            cc::report_error(
                c, loc,
                "invalid application of 'alignof' to sizeless type '%s'",
                cc::tyname(c, cc::node_at(c, n)->ty));
        return cc::node_integer_new(c, cc::alignof_expression_build(c, n),
                                    c->t_size, loc);
    }
    case cc::KW___extension__:
        cc::next(c);
        c->in_extension++;
        n = cc::cast_expression_parse(c);
        c->in_extension--;
        return n;
    case cc::KW___real__:
    case cc::KW___real:
    case cc::KW___imag__:
    case cc::KW___imag: {
        bool im = kw == cc::KW___imag__ || kw == cc::KW___imag;

        cc::next(c);
        n = cc::cast_expression_parse(c);
        if (cc::node_is_error(c, n))
            return n;
        if (cc::type_is_complex(c, cc::node_at(c, n)->ty))
            return cc::complex_part(c, n, im);
        n = cc::node_rvalue(c, n);
        if (!cc::type_is_arithmetic(c, cc::node_at(c, n)->ty))
            cc::report_error(c, loc, "invalid type '%s' to %s operator", "",
                             im ? "__imag" : "__real");
        if (im) /* of a real value: 0 (the operand still evaluated) */
            return cc::node_new_operands(
                c, cc::AstNodeComma,
                cc::ast_type_unqualified(cc::node_at(c, n)->ty), loc, n,
                cc::lowering_zero(c, cc::node_at(c, n)->ty, loc));
        return n;
    }
    default:
        return cc::primary_postfix_parse(c, loc);
    }
}

static uint32_t unary(cc::Context *c)
{
    const pp::Ptok *t = cc::tok(c);
    uint32_t b = t->loc, n = 0;

    switch (t->kind) {
    case lex::LexTokenPlusPlus:
    case lex::LexTokenMinusMinus:
    case lex::LexTokenAmpersand:
    case lex::LexTokenStar:
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
    case lex::LexTokenTilde:
    case lex::LexTokenExclamation:
    case lex::LexTokenAmpersandAmpersand:
        n = cc::unary_operator_parse(c);
        break;
    case lex::LexTokenIdentifier:
        switch (cc::token_keyword(t)) {
        case cc::KW_sizeof:
        case cc::KW__Countof:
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

/* clang's checkIntToPointerCast and its opposite: what an explicit cast
   between a pointer and a narrower integer loses or makes up */
static void pointer_integer_cast_check(cc::Context *c, uint32_t n,
                                       cc::AstQualifiedType to, uint32_t loc)
{
    static constexpr std::array<const char *, 2> to_enum = {
        "pointer-to-int-cast", nullptr};
    static constexpr std::array<const char *, 2> void_to_int = {
        "pointer-to-int-cast", nullptr};
    static constexpr std::array<const char *, 4> void_to_enum = {
        "void-pointer-to-int-cast", "pointer-to-enum-cast",
        "pointer-to-int-cast", nullptr};
    static constexpr std::array<const char *, 2> to_void = {
        "int-to-pointer-cast", nullptr};
    const cc::AstQualifiedType from = cc::node_at(c, n)->ty;
    const bool to_pointer = cc::type_is_pointer(c, to);
    const cc::AstQualifiedType pointer = to_pointer ? to : from,
                               integer = to_pointer ? from : to;
    if (c->in_body || to_pointer == cc::type_is_pointer(c, from) ||
        !cc::type_is_pointer(c, pointer) || !cc::type_is_integer(c, integer) ||
        cc::type_kind(c, integer) == cc::AstTypeBool ||
        cc::type_size(c, integer) >= cc::type_size(c, pointer))
        return;
    const bool of_void = cc::type_is_void(c, cc::type_at(c, pointer)->base),
               of_enum = cc::type_kind(c, integer) == cc::AstTypeEnum;
    I128 value = 0;
    if (to_pointer && (of_enum || cc::constant_integer(c, n, &value)))
        return;
    diag::Span range = {.b = loc, .e = cc::node_range(c, n).e};
    const char *flag = nullptr;
    const char *const *groups = nullptr;
    c->dms = "("; /* (a macro's cast: at its invocation) */
    if (to_pointer) {
        flag = of_void ? "int-to-void-pointer-cast" : "int-to-pointer-cast";
        diag::next_id = of_void ? "warn_int_to_void_pointer_cast"
                                : "warn_int_to_pointer_cast";
        if (of_void)
            groups = to_void.data();
        cc::report_warning(c, flag, true, groups, loc, &range, 1, nullptr, 0,
                           "cast to '%s' from smaller integer type '%s'",
                           cc::tyname(c, to), cc::tyname(c, from));
        return;
    }
    if (of_enum) {
        flag = of_void ? "void-pointer-to-enum-cast" : "pointer-to-enum-cast";
        diag::next_id = of_void ? "warn_void_pointer_to_enum_cast"
                                : "warn_pointer_to_enum_cast";
        groups = of_void ? void_to_enum.data() : to_enum.data();
    } else if (of_void) {
        flag = "void-pointer-to-int-cast";
        diag::next_id = "warn_void_pointer_to_int_cast";
        groups = void_to_int.data();
    } else {
        flag = "pointer-to-int-cast";
        diag::next_id = "warn_pointer_to_int_cast";
    }
    cc::report_warning(c, flag, true, groups, loc, &range, 1, nullptr, 0,
                       "cast to smaller integer type '%s' from '%s'",
                       cc::tyname(c, to), cc::tyname(c, from));
}

static uint32_t explicit_cast_build(cc::Context *c, uint32_t n,
                                    cc::AstQualifiedType to, uint32_t loc)
{
    int k = 0;
    uint32_t r = 0;

    if (cc::node_is_error(c, n))
        return n;
    n = cc::conversion_decay(c, n);
    if (cc::type_is_void(c, to))
        return cc::cast_insert(c, n, cc::ast_type_unqualified(to),
                               cc::AstCastVoid);
    if (cc::type_kind(c, to) == cc::AstTypeUnion &&
        !cc::type_is_compatible(c, to, cc::node_at(c, n)->ty)) {
        if (!cc::conversion_is_union_target(c, to, n)) {
            diag::Span sp = cc::node_range(c, n);

            cc::report(c, "error", loc, &sp, 1, nullptr, 0,
                       "cast to union type from type '%s' not present in union",
                       cc::tyname(c, cc::node_at(c, n)->ty));
        }
        return cc::cast_insert(c, n, cc::ast_type_unqualified(to),
                               cc::AstCastUnion);
    }
    if (cc::type_is_bool_vector(c, to) &&
        cc::type_is_arithmetic(c, cc::node_at(c, n)->ty))
        return cc::conversion_apply(
            c, n, to); /* explicit scalar casts splat the converted boolean */
    if ((cc::type_is_bool_vector(c, to) ||
         cc::type_is_bool_vector(c, cc::node_at(c, n)->ty)) &&
        !cc::type_is_compatible(c, to, cc::node_at(c, n)->ty)) {
        cc::report_error(
            c, loc, "invalid conversion between vector type '%s' and type '%s'",
            cc::tyname(c, to), cc::tyname(c, cc::node_at(c, n)->ty));
        return cc::cast_insert(c, n, cc::ast_type_unqualified(to),
                               cc::AstCastNop);
    }
    if (cc::type_is_vector(c, to) &&
        cc::type_is_vector(c, cc::node_at(c, n)->ty) &&
        cc::type_at(c, to)->size == cc::type_at(c, cc::node_at(c, n)->ty)->size)
        return cc::cast_insert(c, n, cc::ast_type_unqualified(to),
                               cc::AstCastNop);
    if (cc::type_is_vector(c, to) !=
            cc::type_is_vector(c, cc::node_at(c, n)->ty) &&
        (cc::type_is_vector(c, to) || cc::type_is_scalar(c, to))) {
        /* GNU: a vector and a scalar of the same size reinterpret the bits */
        uint32_t from = cc::node_rvalue(c, n);

        if (cc::type_size(c, to) !=
                cc::type_size(c, cc::node_at(c, from)->ty) ||
            (!cc::type_is_vector(c, to) && !cc::type_is_arithmetic(c, to) &&
             !cc::type_is_pointer(c, to))) {
            cc::AstQualifiedType vt = cc::type_is_vector(c, to)
                                          ? to
                                          : cc::node_at(c, n)->ty,
                                 st = cc::type_is_vector(c, to)
                                          ? cc::node_at(c, n)->ty
                                          : to;

            cc::report_error(c, loc,
                             "invalid conversion between vector type '%s' and "
                             "%s type '%s' of different size",
                             cc::tyname(c, vt),
                             cc::type_is_integer(c, st) ? "integer" : "scalar",
                             cc::tyname(c, st));
            return cc::cast_insert(
                c, from, cc::ast_type_unqualified(to),
                cc::AstCastNop); /* the cast's type: no follow-on errors (no code is generated) */
        }
        return cc::cast_insert(c, from, cc::ast_type_unqualified(to),
                               cc::type_is_vector(c, to)
                                   ? cc::AstCastUnion
                                   : cc::AstCastVectorBits);
    }
    if (cc::type_is_complex(c, to) ||
        (cc::type_is_complex(c, cc::node_at(c, n)->ty) &&
         cc::type_is_arithmetic(c, to))) {
        uint32_t r3 = 0;

        if (!cc::type_is_arithmetic(c, cc::node_at(c, n)->ty) &&
            !cc::type_is_complex(c, cc::node_at(c, n)->ty)) {
            cc::report_error(
                c, loc,
                "used type '%s' where arithmetic or pointer type is required",
                cc::tyname(c, cc::node_at(c, n)->ty));
            return n;
        }
        r3 = cc::conversion_apply(c, cc::node_rvalue(c, n),
                                  cc::ast_type_unqualified(to));
        return r3;
    }
    if (!cc::type_is_scalar(c, to) &&
        !cc::type_is_compatible(c, to, cc::node_at(c, n)->ty)) {
        cc::report_error(
            c, loc,
            "used type '%s' where arithmetic or pointer type is required",
            cc::tyname(c, cc::node_at(c, n)->ty));
        return n;
    }
    cc::pointer_integer_cast_check(c, n, to, loc);
    if (cc::type_is_integer(c, cc::node_at(c, n)->ty))
        n = cc::node_rvalue(c, n);
    k = cc::conversion_cast_kind(c, cc::node_at(c, n)->ty,
                                 cc::ast_type_unqualified(to), n);
    if (k < 0 && cc::type_is_scalar(c, to) &&
        !cc::type_is_scalar(c, cc::node_at(c, n)->ty)) {
        diag::Span r2 = cc::node_range(c, n);

        cc::report(
            c, "error", r2.b, &r2, 1, nullptr, 0,
            "operand of type '%s' where arithmetic or pointer type is required",
            cc::tyname(c, cc::node_at(c, n)->ty));
        n = cc::node_integer_new(c, 0, cc::ast_type_unqualified(to), loc);
        cc::node_at(c, n)->flags |= cc::AstNodeFlagError;
        return n;
    }
    if (k < 0) {
        cc::report_error(c, loc, "invalid cast");
        return n;
    }
    if (k == cc::AstCastNullPointer)
        k = cc::
            AstCastIntegerToPointer; /* keep (void *)0 recognisable as a cast */
    r = cc::cast_insert(c, n, cc::ast_type_unqualified(to), k);
    cc::node_at(c, r)->loc = loc;
    return r;
}

/* Evaluate and capture only bounds introduced by this type-name. Typedef
   bounds already have their saved value from the declaration. A synthetic
   one-dimensional char array lets the existing VLA cache retain each bound. */
uint32_t vla_bounds_capture(cc::Context *c, cc::AstQualifiedType ty,
                            uint32_t first, uint32_t value, uint32_t loc)
{
    uint32_t effects = 0;

    for (cc::AstQualifiedType t = ty;
         cc::type_is_pointer(c, t) || cc::type_is_array(c, t);
         t = cc::type_at(c, t)->base) {
        const cc::Ctype *a = cc::type_at(c, t);
        if (a->kind == cc::AstTypeArray && (a->flags & cc::AstTypeFlagVla) &&
            a->n >= first && a->n) {
            uint32_t bound = a->n;
            cc::AstQualifiedType bt =
                cc::type_vla(c, cc::type_basic(cc::AstTypeChar), bound);
            uint32_t fix =
                cc::node_new(c, cc::AstNodeSizeofVla, c->t_size, loc);

            cc::node_at(c, fix)->a = bound;
            cc::node_at(c, fix)->b = bt;
            cc::node_at(c, fix)->aux =
                1; /* capture the bound before reading the cached size */
            if (effects) {
                effects = cc::node_new_operands(c, cc::AstNodeComma, c->t_size,
                                                loc, effects, fix);
            } else {
                effects = fix;
            }
        }
    }
    if (!effects)
        return value;
    if (cc::node_at(c, value)->flags & cc::AstNodeFlagLvalue) {
        /* Sequence through the address so a compound literal stays an lvalue,
		   including when a later postfix operator modifies it. */
        cc::AstQualifiedType vt = cc::node_at(c, value)->ty,
                             pt = cc::type_pointer(c, vt);
        uint32_t address =
            cc::node_new_operands(c, cc::AstNodeAddress, pt, loc, value, 0);
        uint32_t sequence = cc::node_new_operands(c, cc::AstNodeComma, pt, loc,
                                                  effects, address);
        uint32_t result = cc::node_new_operands(c, cc::AstNodeDereference, vt,
                                                loc, sequence, 0);

        cc::node_at(c, result)->flags = cc::node_at(c, value)->flags;
        return result;
    }
    return cc::node_new_operands(c, cc::AstNodeComma, cc::node_at(c, value)->ty,
                                 loc, effects, value);
}

/* (type-name) cast-expression or compound literal; '(' (at loc) is consumed */
static VNOINLINE uint32_t cast_parenthesized_parse(cc::Context *c, uint32_t loc)
{
    {
        uint32_t n = 0, first_bound = c->nnode;
        int e0 = c->errors;
        cc::AstQualifiedType ty = 0;
        bool bad = false;
        bool mac = c->previous.flags & pp::PpTokenFlagFromMacro; /* the '(' */

        ty = cc::type_name_parse(c);
        bad = c->errors !=
              e0; /* the type had its error: clang's invalid cast, silent */
        cc::token_expect_match(c, lex::LexTokenRightParen, loc);
        if (cc::token_is(c, lex::LexTokenLeftBrace)) { /* compound literal */
            uint32_t init = 0, s = 0;
            bool st = !c->fn;

            init = cc::initializer_parse(c, &ty, st);
            s = cc::symbol_new(c, cc::AstSymbolVariable, 0, ty, loc);
            c->syms[s].body = init;
            if (st) {
                c->syms[s].sc = cc::AstStorageStatic;
            } else {
                c->syms[s].sc = cc::AstStorageAuto;
            }
            if (st)
                c->syms[s].flags |=
                    cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined;
            n = cc::node_new_operands(c, cc::AstNodeCompoundLiteral, ty, loc,
                                      init, s);
            cc::node_at(c, n)->flags = cc::AstNodeFlagLvalue;
            return cc::postfix_parse(
                c, cc::vla_bounds_capture(c, ty, first_bound, n, loc));
        }
        {
            uint32_t td = c->tn_tdef, r = 0;

            n = cc::cast_expression_parse(c);
            if (bad) [[unlikely]]
                return cc::node_error_new(c, loc);
            r = cc::explicit_cast_build(c, n, ty, loc);
            /* an explicit cast to a typedef in a body: its name on the node's free b (-Wformat) */
            if (td && c->fn && r != n &&
                cc::node_at(c, r)->op == cc::AstNodeCast &&
                !cc::node_at(c, r)->b)
                cc::node_at(c, r)->b = td;
            if (mac && r != n && cc::node_at(c, r)->op == cc::AstNodeCast)
                cc::node_at(c, r)->flags |= cc::AstNodeFlagFromMacro;
            return cc::vla_bounds_capture(c, ty, first_bound, r, loc);
        }
    }
}

/* clang: "(doubl)x", a typo of a type keyword in parentheses before an operand,
   is reported with the keyword and parsed as a cast; '(' is consumed */
static bool cast_is_parenthesized_type_typo(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    uint32_t kw = 0;
    int k = 0;

    if (t->kind != lex::LexTokenIdentifier || cc::token_keyword(t) ||
        cc::symbol_lookup(c, t->id) ||
        cc::token_peek(c, 1)->kind != lex::LexTokenRightParen)
        return false; /* declared: no peek */
    k = cc::token_peek(c, 2)->kind;
    if (k != lex::LexTokenIdentifier && k != lex::LexTokenNumber &&
        k != lex::LexTokenCharacter && k != lex::LexTokenLeftParen)
        return false;
    t = cc::tok(c);
    if (!(kw = cc::typo_keyword_find(c, t->id, cc::CcTypoKeywordsType)) ||
        !(cc::keyword_class[cc::keyword_map[kw]] &
          cc::CcKeywordClassStartsType))
        return false;
    cc::undeclared_report(c, "use of undeclared identifier", t->id, t->loc,
                          true, cc::CcTypoKeywordsType, &kw);
    cc::tok(c)->id = kw;
    return true;
}

uint32_t cast_expression_parse(cc::Context *c)
{
    uint32_t b = cc::tok(c)->loc, n = 0;

    if (port::
            stack_guard_low()) /* every nested expression comes through here */
        cc::report_fatal(c, b, "expression nested too deeply");

    if (cc::token_is(c, lex::LexTokenLeftParen)) {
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
    case lex::LexTokenStar:
    case lex::LexTokenSlash:
    case lex::LexTokenPercent:
        return 10;
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
        return 9;
    case lex::LexTokenLessLess:
    case lex::LexTokenGreaterGreater:
        return 8;
    case lex::LexTokenLess:
    case lex::LexTokenLessEqual:
    case lex::LexTokenGreater:
    case lex::LexTokenGreaterEqual:
        return 7;
    case lex::LexTokenEqualEqual:
    case lex::LexTokenExclamationEqual:
        return 6;
    case lex::LexTokenAmpersand:
        return 5;
    case lex::LexTokenCaret:
        return 4;
    case lex::LexTokenPipe:
        return 3;
    case lex::LexTokenAmpersandAmpersand:
        return 2;
    case lex::LexTokenPipePipe:
        return 1;
    default:
        return 0;
    }
}

static inline void binary_self_compare_check(cc::Context *c, int op, uint32_t l,
                                             uint32_t r, uint32_t loc)
{
    if (cc::type_is_float(c, cc::node_at(c, l)->ty) ||
        cc::type_is_float(c, cc::node_at(c, r)->ty) ||
        !cc::expression_is_same_reference(c, l, r, 0))
        return;
    cc::expression_self_compare_warn(c, op, l, r, loc);
}

static inline void binary_pointer_compare_check(cc::Context *c, int op,
                                                uint32_t l, uint32_t r)
{
    if (op != lex::LexTokenEqualEqual && op != lex::LexTokenExclamationEqual)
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
    const cc::Node *x = cc::node_at(c, n);
    cc::Value v{};

    if (x->op != cc::AstNodeBinary ||
        !cc::type_is_integer(c, cc::node_at(c, x->a)->ty) ||
        !cc::type_is_integer(c, cc::node_at(c, x->b)->ty))
        return;
    { /* cheap first: an operand narrower than the comparison (or bool) */
        uint64_t cw = cc::type_size(c, cc::node_at(c, x->a)->ty);
        cc::AstQualifiedType
            ta = cc::node_at(c, cc::node_without_implicit(c, x->a))->ty,
            tb = cc::node_at(c, cc::node_without_implicit(c, x->b))->ty;
        bool na = cc::type_is_integer(c, ta) &&
                  (cc::type_size(c, ta) < cw ||
                   cc::type_kind(c, ta) == cc::AstTypeBool);
        bool nb = cc::type_is_integer(c, tb) &&
                  (cc::type_size(c, tb) < cw ||
                   cc::type_kind(c, tb) == cc::AstTypeBool);

        if (!na && !nb) [[likely]]
            return;
        if (na && cc::eval(c, x->b, &v) && v.kind == cc::CcValueInteger)
            cc::expression_range_compare_warn(c, n, 1, loc);
        else if (nb && cc::eval(c, x->a, &v) && v.kind == cc::CcValueInteger)
            cc::expression_range_compare_warn(c, n, 0, loc);
    }
}

static uint32_t binary_parse(cc::Context *c, int minp);

static VNOINLINE uint32_t binary_operators_parse(cc::Context *c, int minp,
                                                 uint32_t l, uint32_t b)
{
    for (;;) {
        int op = cc::tok(c)->kind, p = cc::binary_precedence(op);
        uint32_t loc = 0, r = 0;

        if (!p || p < minp)
            return l;
        bool mac = cc::tok(c)->flags & pp::PpTokenFlagFromMacro;

        loc = cc::tok(c)->loc;
        cc::next(c);
        {
            /* 0 && r, 1 || r: r is not evaluated (no runtime-behaviour warnings) */
            cc::Value cv{};
            bool dead = (op == lex::LexTokenAmpersandAmpersand ||
                         op == lex::LexTokenPipePipe) &&
                        cc::eval(c, l, &cv) && cv.kind == cc::CcValueInteger &&
                        (cv.i != 0) == (op == lex::LexTokenPipePipe);

            bool lg = op == lex::LexTokenAmpersandAmpersand ||
                      op == lex::LexTokenPipePipe;

            c->dead += dead;
            c->cnd +=
                lg; /* (a conditional branch: -Wsometimes-uninitialized's filter) */
            r = cc::binary_parse(c, p + 1);
            c->cnd -= lg;
            c->dead -= dead;
        }
        if (cc::node_is_error(c, l) || cc::node_is_error(c, r)) [[unlikely]] {
            l = cc::node_error_new(c, loc);
            if (mac)
                cc::node_at(c, l)->flags |= cc::AstNodeFlagFromMacro;
            cc::node_span_set(c, l, b);
        } else {
            uint32_t l0 = l;

            if ((op == lex::LexTokenAmpersandAmpersand ||
                 op == lex::LexTokenPipePipe) &&
                !mac)
                cc::expression_logical_constant_check(c, op, l, r, loc);
            else if (lex::token_is_comparison(op) && !mac) {
                cc::binary_self_compare_check(c, op, l, r, loc);
                if (cc::type_is_pointer(c, cc::node_at(c, l)->ty) ||
                    cc::type_is_pointer(c, cc::node_at(c, r)->ty) ||
                    cc::type_is_array(c, cc::node_at(c, l)->ty) ||
                    cc::type_is_array(c, cc::node_at(c, r)->ty) ||
                    cc::type_is_function(c, cc::node_at(c, l)->ty) ||
                    cc::type_is_function(c, cc::node_at(c, r)->ty)) [[unlikely]]
                    cc::binary_pointer_compare_check(c, op, l, r);
            }
            cc::expression_runtime_warn(c, op, l, r, loc);
            l = cc::bitint_node_fold(c, cc::binary_build(c, op, l, r, loc));
            if (mac)
                cc::node_at(c, l)->flags |= cc::AstNodeFlagFromMacro;
            cc::node_span_set(c, l, b);
            if (lex::token_is_comparison(op) && !mac &&
                !cc::report_runtime_is_quiet(c))
                cc::binary_range_compare_check(c, l, loc);
            if (op == lex::LexTokenPlus || op == lex::LexTokenMinus ||
                op == lex::LexTokenStar)
                cc::expression_overflow_warn(c, op, l, loc, l0, r);
            else if ((cc::node_at(c, l0)->flags | cc::node_at(c, r)->flags) &
                     cc::AstNodeFlagOverflowReported)
                cc::node_at(c, l)->flags |= cc::AstNodeFlagOverflowReported;
        }
    }
}

static uint32_t binary_parse(cc::Context *c, int minp)
{
    uint32_t b = cc::tok(c)->loc, l = cc::cast_expression_parse(c);
    int p = cc::binary_precedence(cc::tok(c)->kind);

    if (!p || p < minp) [[likely]]
        return l;
    return cc::binary_operators_parse(c, minp, l, b);
}

static VNOINLINE uint32_t conditional_rest_parse(cc::Context *c, uint32_t cnd)
{
    {
        uint32_t loc = cc::tok(c)->loc, a = 0, b = 0;

        cc::Value cv{};
        int k = 0;

        cc::next(c);
        if (!cc::type_is_bool_vector(c, cc::node_at(c, cnd)->ty))
            cnd = cc::condition_scalar(c, cc::conversion_decay(c, cnd),
                                       "conditional");
        if (cc::eval(c, cnd, &cv) && cv.kind == cc::CcValueInteger) {
            k = static_cast<int>(cv.i != 0);
        } else {
            k = -1;
        }
        c->dead += k == 0;
        c->cnd++;
        if (!cc::token_is(c, lex::LexTokenColon))
            a = cc::expr(c);
        else
            cc::report_extension(
                cc::at_token(c, ":"), "gnu-conditional-omitted-operand",
                cc::warning_group_gnu, cc::tok(c)->loc,
                "use of GNU ?: conditional expression extension, omitting "
                "middle operand");
        c->dead -= k == 0;
        cc::token_expect(c, lex::LexTokenColon, "':'");
        c->dead += k == 1;
        b = cc::conditional_parse(c);
        c->cnd--;
        c->dead -= k == 1;
        if (cc::node_is_error(c, cnd) || (a && cc::node_is_error(c, a)) ||
            cc::node_is_error(c, b))
            return cc::node_error_new(c, loc);
        return cc::conditional_build(c, cnd, a, b, loc);
    }
}

uint32_t conditional_parse(cc::Context *c)
{
    uint32_t cnd = cc::binary_parse(c, 1);

    if (!cc::token_is(c, lex::LexTokenQuestion)) [[likely]]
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
    case lex::LexTokenEqual:
        return -1;
    case lex::LexTokenStarEqual:
        return lex::LexTokenStar;
    case lex::LexTokenSlashEqual:
        return lex::LexTokenSlash;
    case lex::LexTokenPercentEqual:
        return lex::LexTokenPercent;
    case lex::LexTokenPlusEqual:
        return lex::LexTokenPlus;
    case lex::LexTokenMinusEqual:
        return lex::LexTokenMinus;
    case lex::LexTokenLessLessEqual:
        return lex::LexTokenLessLess;
    case lex::LexTokenGreaterGreaterEqual:
        return lex::LexTokenGreaterGreater;
    case lex::LexTokenAmpersandEqual:
        return lex::LexTokenAmpersand;
    case lex::LexTokenCaretEqual:
        return lex::LexTokenCaret;
    case lex::LexTokenPipeEqual:
        return lex::LexTokenPipe;
    default:
        return 0;
    }
}

static VNOINLINE uint32_t assignment_rest_parse(cc::Context *c, uint32_t l,
                                                int op)
{
    uint32_t loc = cc::tok(c)->loc, r = 0;
    bool mac = cc::tok(c)->flags & pp::PpTokenFlagFromMacro;

    cc::next(c);
    {
        uint32_t pend = c->uv_asg;

        c->uv_asg = 0;
        r = cc::assignment_parse(c);
        if (pend) [[unlikely]] {
            c->syms[pend].flags &= static_cast<uint32_t>(
                ~cc::
                    AstSymbolFlagUninitializedPending); /* (after the right side: "z = z + 1" reads z first) */
            c->uv_asg = 0;
        }
    }
    if (cc::node_is_error(c, l) || cc::node_is_error(c, r))
        return cc::node_error_new(c, loc);
    if (op < 0 && !mac &&
        !(c->previous.flags &
          pp::PpTokenFlagFromMacro)) /* (the right side's last token) */
        cc::expression_self_assign_warn(c, l, r, loc);
    int selected = 0;
    if (op < 0) {
        selected = 0;
    } else {
        selected = op;
    }
    r = cc::assignment_build(c, selected, l, r, loc);
    if (mac)
        cc::node_at(c, r)->flags |= cc::AstNodeFlagFromMacro;
    return r;
}

uint32_t assignment_parse(cc::Context *c)
{
    uint32_t l = cc::conditional_parse(c);
    int op = cc::assignment_operator(cc::tok(c)->kind);

    if (!op) [[likely]]
        return l;
    return cc::assignment_rest_parse(c, l, op);
}

static VNOINLINE uint32_t comma_rest_parse(cc::Context *c, uint32_t l,
                                           uint32_t begin)
{
    while (cc::token_is(c, lex::LexTokenComma) &&
           !cc::token_is_not_expression_start(c, cc::token_peek(c, 1))) {
        uint32_t loc = cc::tok(c)->loc, r = 0;

        cc::next(c);
        r = cc::assignment_parse(c);
        if (cc::node_is_error(c, l) || cc::node_is_error(c, r)) [[unlikely]] {
            l = cc::node_error_new(c, loc);
            continue;
        }
        cc::unused_value_check(c, l, true);
        cc::unused_set_only_check(
            c, l); /* (a discarded value: clang's IgnoredValueConversions) */
        l = cc::node_new_operands(
            c, cc::AstNodeComma,
            cc::ast_type_unqualified(
                cc::node_at(c, cc::conversion_decay(c, r))->ty),
            loc, l, cc::conversion_decay(c, r));
        cc::node_span_set(c, l, begin);
    }
    return l;
}

uint32_t expr(cc::Context *c)
{
    const uint32_t begin = cc::tok(c)->loc;
    uint32_t l = cc::assignment_parse(c);

    if (!cc::token_is(c, lex::LexTokenComma)) [[likely]]
        return l;
    return cc::comma_rest_parse(c, l, begin);
}

/* a constant expression as an int (array sizes, widths, enum values, cases) */
bool constant_expression_parse(cc::Context *c, I128 *v, uint32_t *np)
{
    uint32_t n = 0;

    c->cexpr++;
    n = cc::node_rvalue(c, cc::conditional_parse(c));
    c->cexpr--;
    if (np)
        *np = n;
    cc::Value wide{};
    if (cc::type_is_bitint(c, cc::node_at(c, n)->ty) &&
        cc::constant_eval(c, n, &wide) && wide.kind == cc::CcValueBitint) {
        if (wide.ice &&
            cc::bitint_conversion_is_exact(c, &wide, cc::node_at(c, n)->ty,
                                           cc::type_basic(cc::AstTypeInt128))) {
            *v = wide.i;
            return true;
        }
        cc::report_error(c, cc::node_at(c, n)->loc,
                         "wide integer constant is not representable in this "
                         "128-bit constant-expression context");
        *v = 0;
        return false;
    }
    if (!cc::constant_integer(c, n, v)) {
        cc::report_error(c, cc::node_at(c, n)->loc,
                         "expression is not an integer constant expression");
        *v = 0;
        return false;
    }
    return true;
}

} // namespace cc

} // extern "C++"
