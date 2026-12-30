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
static uint32_t sizeof_type_build(Context *c, AstQualifiedType t, uint32_t loc,
                                  uint32_t e, diag::Span r)
{
    AstTypeKind k = type_kind(c, t);

    if (k == AstTypeKind::SveBuiltin) {
        report_error(c, loc,
                     "invalid application of 'sizeof' to sizeless type '%s'",
                     tyname(c, t));
        return node_integer_new(c, 0, c->t_size, loc);
    }
    if (k == AstTypeKind::Array && (type_at(c, t)->flags & AstTypeFlagVla)) {
        uint32_t n = node_new(c, AstNodeKind::SizeofVla, c->t_size, loc);

        node_at(c, n)->a = e;
        node_at(c, n)->b = t;
        return n;
    }
    if (k == AstTypeKind::Void || k == AstTypeKind::Function) {
        report_extension(at_token(c, "sizeof"), "pointer-arith",
                         warning_group_pedantic, loc,
                         "invalid application of 'sizeof' to a %s type",
                         k == AstTypeKind::Void ? "void" : "function");
        return node_integer_new(c, 1, c->t_size, loc);
    }
    if (!type_complete(c, t)) {
        r = e ? node_range(c, e)
              : VCC_LITERAL(diag::Span, r.b, pp::token_end_find(c->p, r.e));
        report(c, "error", loc, common::vspan(&r, 1), {},
               "invalid application of 'sizeof' to an incomplete type '%s'",
               tyname(c, t));
        if (type_is_record(c, t) || k == AstTypeKind::Enum)
            report_note(c, c->types.tags[type_at(c, t)->aux].loc,
                        "forward declaration of '%s'", tyname(c, t));
    }
    return node_integer_new(c, static_cast<I128>(type_size(c, t)), c->t_size,
                            loc);
}

/* _Countof's value for the array type t (C2y 6.5.4.5): an integer constant
   where the outermost bound is one, else a size_t; e: its operand, or 0 */
static uint32_t countof_build(Context *c, AstQualifiedType t, uint32_t loc,
                              uint32_t e, diag::Span r)
{
    uint32_t at = loc;
    if (e) {
        r = node_range(c, e);
        at = r.b;
    }
    if (type_kind(c, t) == AstTypeKind::Function) {
        report(c, "error", at, common::vspan(&r, 1), {},
               "invalid application of '_Countof' to a function type");
        return node_integer_new(c, 1, c->t_size, loc);
    }
    if (!type_is_array(c, t)) {
        report_error(
            c, at,
            "'_Countof' requires an argument of array type; '%s' invalid",
            tyname(c, t));
        return node_integer_new(c, 1, c->t_size, loc);
    }
    if (!type_complete(c, t)) {
        if (!e)
            r.e = pp::token_end_find(c->p, r.e);
        report(c, "error", at, common::vspan(&r, 1), {},
               "invalid application of '_Countof' to an incomplete type '%s'",
               tyname(c, t));
        return node_integer_new(c, 1, c->t_size, loc);
    }
    const Ctype *array = type_at(c, t);
    if (!(array->flags & AstTypeFlagVla))
        return node_integer_new(c, static_cast<I128>(type_array_length(c, t)),
                                c->t_size, loc);
    uint32_t bound = array->n;
    if (bound && node_at(c, bound)->op == AstNodeKind::Number)
        return node_integer_new(c, c->ipool[node_at(c, bound)->a], c->t_size,
                                loc);
    /* the bytes of char[bound]; a variable's bound is the one it was declared
       with, and has no value to compute */
    if (e && node_at(c, e)->op == AstNodeKind::Variable)
        e = 0;
    return node_new_operands(c, AstNodeKind::SizeofVla, c->t_size, loc, e,
                             type_vla(c, type_basic(AstTypeKind::Char), bound));
}

static uint32_t alignof_expression_build(Context *c, uint32_t e)
{
    const Node *x = node_at(c, e);
    uint32_t a = type_alignment(c, x->ty);

    if (x->op == AstNodeKind::Member)
        return c->types.tags[x->b].f[x->c].align;
    if (x->op == AstNodeKind::Variable && c->syms[x->a].align > a)
        a = c->syms[x->a].align;
    if (type_is_array(c, x->ty)) {
        AstQualifiedType t = x->ty;

        while (type_is_array(c, t))
            t = type_at(c, t)->base;
        common::keep_max(a, type_alignment(c, t));
    }
    return a;
}

static uint32_t unary(Context *c);

/* the operand of sizeof/_Alignof: "( type-name )" gives UINT32_MAX, *ty and its
   span in *r (if r), anything else the (unevaluated) unary expression; '(' is
   consumed before looking at the type */
static uint32_t sizeof_operand_parse(Context *c, AstQualifiedType *ty,
                                     diag::Span *r = {})
{
    uint32_t n = 0;

    if (token_is(c, lex::LexTokenLeftParen)) {
        uint32_t ploc = tok(c)->loc;

        next(c);
        if (token_is_type_start(c, tok(c))) {
            *ty = type_name_parse(c);
            token_expect_match(c, lex::LexTokenRightParen, ploc);
            if (r)
                *r = VCC_LITERAL(
                    diag::Span, ploc,
                    c->previous
                        .loc); /* resolved by cc_sizeof_type_build if needed */
            return UINT32_MAX;
        }
        c->unevaluated++;
        n = postfix_parse(c, parenthesized_parse(c, ploc));
        c->unevaluated--;
        return n;
    }
    c->unevaluated++;
    n = unary(c);
    c->unevaluated--;
    return n;
}

/* the rest of sizeof (ty){...}'s operand, at its '{' */
static uint32_t sizeof_compound_literal_parse(Context *c, AstQualifiedType ty,
                                              uint32_t loc)
{
    uint32_t init = initializer_parse(c, &ty, !c->fn);
    uint32_t s = symbol_new(c, AstSymbolKind::Variable, 0, ty, loc);
    uint32_t literal =
        node_new_operands(c, AstNodeKind::CompoundLiteral, ty, loc, init, s);
    node_at(c, literal)->flags = AstNodeFlagLvalue;
    return postfix_parse(c, literal);
}

static VNOINLINE uint32_t unary_operator_parse(Context *c)
{
    pp::Ptok *t = tok(c);
    uint32_t loc = t->loc, n = 0;
    int kw = token_keyword(t);

    switch (t->kind) {
    case lex::LexTokenPlusPlus:
    case lex::LexTokenMinusMinus: {
        AstNodeKind op = t->kind == lex::LexTokenPlusPlus
                             ? AstNodeKind::PreIncrement
                             : AstNodeKind::PreDecrement;

        next(c);
        /* Parenthesized type-names may begin an lvalue compound literal. */
        n = cast_expression_parse(c);
        if (node_is_error(c, n))
            return n;
        node_require_lvalue(c, n, t->loc);
        if (type_is_complex(c, node_at(c, n)->ty))
            return complex_increment(c, n, op, loc);
        if ((type_at(c, node_at(c, n)->ty)->flags & AstTypeFlagAtomic) &&
            atomic_wide_type_is_wide(c, node_at(c, n)->ty)) {
            return atomic_wide_assignment_build(c, n, 0,
                                                op == AstNodeKind::PreIncrement
                                                    ? lex::LexTokenPlus
                                                    : lex::LexTokenMinus,
                                                false, loc);
        }
        node_require_scalar(c, n, "increment");
        if (type_is_pointer(c, node_at(c, n)->ty) &&
            type_kind(c, type_at(c, node_at(c, n)->ty)->base) ==
                AstTypeKind::SveBuiltin)
            report_error(c, loc,
                         "arithmetic on a pointer to sizeless type '%s'",
                         tyname(c, type_at(c, node_at(c, n)->ty)->base));
        {
            uint32_t r = node_new(
                c, op,
                ast_type_unqualified(type_unatomic(c, node_at(c, n)->ty)), loc);

            node_at(c, r)->a = n;
            return r;
        }
    }
    case lex::LexTokenAmpersand:
        next(c);
        c->after_amp = token_is(c, lex::LexTokenStar);
        n = cast_expression_parse(c);
        if (node_is_error(c, n))
            return n;
        array_bounds_warn(c, n, true);
        return address_of_build(
            c, n, loc); /* (cc_address_of_build: &r of a register variable) */
    case lex::LexTokenStar: {
        bool amp = c->after_amp;

        c->after_amp = false;
        next(c);
        n = cast_expression_parse(c);
        if (type_kind(c, node_at(c, n)->ty) == AstTypeKind::Function ||
            node_is_error(c, n))
            return n;
        n = dereference_build(c, n, loc);
        if (!amp && !c->unevaluated &&
            node_at(c, n)->op == AstNodeKind::Dereference &&
            type_kind(c, node_at(c, n)->ty) == AstTypeKind::Void) {
            diag::Span r = node_range(c, node_at(c, n)->a);

            report_warning(
                c, "void-ptr-dereference", true, {}, loc, common::vspan(&r, 1),
                {}, "ISO C does not allow indirection on operand of type '%s'",
                tyname(c, node_at(c, node_at(c, n)->a)->ty));
        }
        return n;
    }
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
    case lex::LexTokenTilde: {
        int op = t->kind;

        next(c);
        n = cast_expression_parse(c);
        if (node_is_error(c, n))
            return n;
        n = node_rvalue(c, n);
        if (type_is_complex(c, node_at(c, n)->ty))
            return complex_unary(c, op, n, loc);
        if (type_is_vector(c, node_at(c, n)->ty)
                ? op == lex::LexTokenTilde &&
                      !type_is_integer(c, type_at(c, node_at(c, n)->ty)->base)
                : !type_is_arithmetic(c, node_at(c, n)->ty) ||
                      (op == lex::LexTokenTilde &&
                       !type_is_integer(c, node_at(c, n)->ty))) {
            diag::Span r = node_range(c, n);

            report(c, "error", loc, common::vspan(&r, 1), {},
                   "invalid argument type '%s' to unary expression",
                   tyname(c, node_at(c, n)->ty));
            return node_error_new(c, loc);
        }
        {
            uint32_t r =
                node_new(c, AstNodeKind::Unary, node_at(c, n)->ty, loc);

            node_at(c, r)->aux = static_cast<uint16_t>(op);
            node_at(c, r)->a = n;
            if (op == lex::LexTokenMinus) {
                node_span_set(c, r, loc);
                expression_overflow_warn(c, op, r, loc, n, 0);
            }
            return bitint_node_fold(c, r);
        }
    }
    case lex::LexTokenExclamation: {
        uint32_t r = 0;

        next(c);
        n = cast_expression_parse(c);
        if (node_is_error(c, n))
            return n;
        if (type_is_bool_vector(c, node_at(c, n)->ty)) {
            r = node_new(c, AstNodeKind::Unary,
                         ast_type_unqualified(node_at(c, n)->ty), loc);
            node_at(c, r)->aux = lex::LexTokenTilde,
                       node_at(c, r)->a = node_rvalue(c, n);
            return r;
        }
        n = condition_scalar(c, node_rvalue(c, n), "'!'");
        r = node_new(c, AstNodeKind::Unary, type_basic(AstTypeKind::Int), loc);
        node_at(c, r)->aux = lex::LexTokenExclamation;
        node_at(c, r)->a = n;
        return bitint_node_fold(c, r);
    }
    case lex::LexTokenAmpersandAmpersand: { /* &&label */

        next(c);
        if (!token_is(c, lex::LexTokenIdentifier))
            report_fatal(c, tok(c)->loc, "expected identifier");
        report_extension(at_token(c, "&&"), "gnu-label-as-value",
                         warning_group_gnu, loc,
                         "use of GNU address-of-label extension");
        uint32_t r =
            node_new(c, AstNodeKind::LabelAddress,
                     type_pointer(c, type_basic(AstTypeKind::Void)), loc);
        node_at(c, r)->a = label_reference(c, tok(c)->id, tok(c)->loc);
        c->labels[node_at(c, r)->a].addr_taken = 1;
        next(c);
        return r;
    }
    default:
        break;
    }
    switch (kw) {
    case KW_sizeof: {
        AstQualifiedType ty = 0;
        diag::Span r{};

        next(c);
        n = sizeof_operand_parse(c, &ty, &r);
        if (n == UINT32_MAX) {
            if (token_is(c, lex::LexTokenLeftBrace)) {
                n = sizeof_compound_literal_parse(c, ty, loc);
                return sizeof_type_build(c, node_at(c, n)->ty, loc, n,
                                         VCC_LITERAL(diag::Span, 0, 0));
            }
            return sizeof_type_build(c, ty, loc, 0, r);
        }
        if (node_bitfield(c, n))
            report_error(c, loc,
                         "invalid application of 'sizeof' to bit-field");
        return sizeof_type_build(c, node_at(c, n)->ty, loc, n,
                                 VCC_LITERAL(diag::Span, 0, 0));
    }
    case KW__Countof: {
        static constexpr auto groups =
            std::to_array<const char *>({"pedantic"});
        AstQualifiedType ty = 0;
        diag::Span r = {};

        if (!c->o->c2y)
            report_extension(at_token(c, "_Countof"), "c2y-extensions", groups,
                             loc, "'_Countof' is a C2y extension");
        next(c);
        n = sizeof_operand_parse(c, &ty, &r);
        if (n != UINT32_MAX)
            return countof_build(c, node_at(c, n)->ty, loc, n,
                                 VCC_LITERAL(diag::Span, 0, 0));
        if (!token_is(c, lex::LexTokenLeftBrace))
            return countof_build(c, ty, loc, 0, r);
        n = sizeof_compound_literal_parse(c, ty, loc);
        return countof_build(c, node_at(c, n)->ty, loc, n,
                             VCC_LITERAL(diag::Span, 0, 0));
    }
    case KW__Alignof:
    case KW___alignof__:
    case KW___alignof: {
        AstQualifiedType ty = 0;

        next(c);
        n = sizeof_operand_parse(c, &ty);
        if (n == UINT32_MAX) {
            while (type_is_array(c, ty))
                ty = type_at(c, ty)->base;
            if (type_kind(c, ty) == AstTypeKind::Void ||
                type_kind(c, ty) == AstTypeKind::Function)
                report_extension(
                    c, "pointer-arith", warning_group_pedantic, loc,
                    "invalid application of 'alignof' to a %s type",
                    type_kind(c, ty) == AstTypeKind::Void ? "void"
                                                          : "function");
            if (type_kind(c, ty) == AstTypeKind::SveBuiltin)
                report_error(
                    c, loc,
                    "invalid application of 'alignof' to sizeless type '%s'",
                    tyname(c, ty));
            return node_integer_new(c, type_alignment(c, ty), c->t_size, loc);
        }
        if (type_kind(c, node_at(c, n)->ty) == AstTypeKind::SveBuiltin)
            report_error(
                c, loc,
                "invalid application of 'alignof' to sizeless type '%s'",
                tyname(c, node_at(c, n)->ty));
        return node_integer_new(c, alignof_expression_build(c, n), c->t_size,
                                loc);
    }
    case KW___extension__:
        next(c);
        c->in_extension++;
        n = cast_expression_parse(c);
        c->in_extension--;
        return n;
    case KW___real__:
    case KW___real:
    case KW___imag__:
    case KW___imag: {
        bool im = kw == KW___imag__ || kw == KW___imag;

        next(c);
        n = cast_expression_parse(c);
        if (node_is_error(c, n))
            return n;
        if (type_is_complex(c, node_at(c, n)->ty))
            return complex_part(c, n, im);
        n = node_rvalue(c, n);
        if (!type_is_arithmetic(c, node_at(c, n)->ty))
            report_error(c, loc, "invalid type '%s' to %s operator", "",
                         im ? "__imag" : "__real");
        if (im) /* of a real value: 0 (the operand still evaluated) */
            return node_new_operands(
                c, AstNodeKind::Comma, ast_type_unqualified(node_at(c, n)->ty),
                loc, n, lowering_zero(c, node_at(c, n)->ty, loc));
        return n;
    }
    default:
        return primary_postfix_parse(c, loc);
    }
}

static uint32_t unary(Context *c)
{
    const pp::Ptok *t = tok(c);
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
        n = unary_operator_parse(c);
        break;
    case lex::LexTokenIdentifier:
        switch (token_keyword(t)) {
        case KW_sizeof:
        case KW__Countof:
        case KW__Alignof:
        case KW___alignof__:
        case KW___alignof:
        case KW___extension__:
        case KW___real__:
        case KW___real:
        case KW___imag__:
        case KW___imag:
            n = unary_operator_parse(c);
            break;
        default:
            return primary_postfix_parse(c, b);
        }
        break;
    default:
        return primary_postfix_parse(c, b);
    }
    node_span_set(c, n, b); /* the whole unary expression, for diagnostics */
    return n;
}

/* clang's checkIntToPointerCast and its opposite: what an explicit cast
   between a pointer and a narrower integer loses or makes up */
static void pointer_integer_cast_check(Context *c, uint32_t n,
                                       AstQualifiedType to, uint32_t loc)
{
    static constexpr std::array<const char *, 1> to_enum = {
        "pointer-to-int-cast"};
    static constexpr std::array<const char *, 1> void_to_int = {
        "pointer-to-int-cast"};
    static constexpr std::array<const char *, 3> void_to_enum = {
        "void-pointer-to-int-cast", "pointer-to-enum-cast",
        "pointer-to-int-cast"};
    static constexpr std::array<const char *, 1> to_void = {
        "int-to-pointer-cast"};
    const AstQualifiedType from = node_at(c, n)->ty;
    const bool to_pointer = type_is_pointer(c, to);
    const AstQualifiedType pointer = to_pointer ? to : from,
                           integer = to_pointer ? from : to;
    if (c->in_body || to_pointer == type_is_pointer(c, from) ||
        !type_is_pointer(c, pointer) || !type_is_integer(c, integer) ||
        type_kind(c, integer) == AstTypeKind::Bool ||
        type_size(c, integer) >= type_size(c, pointer))
        return;
    const bool of_void = type_is_void(c, type_at(c, pointer)->base),
               of_enum = type_kind(c, integer) == AstTypeKind::Enum;
    I128 value = 0;
    if (to_pointer && (of_enum || constant_integer(c, n, &value)))
        return;
    diag::Span range = {.b = loc, .e = node_range(c, n).e};
    const char *flag = {};
    diag::WarningGroups groups;
    c->dms = "("; /* (a macro's cast: at its invocation) */
    if (to_pointer) {
        flag = of_void ? "int-to-void-pointer-cast" : "int-to-pointer-cast";
        diag::next_id = of_void ? "warn_int_to_void_pointer_cast"
                                : "warn_int_to_pointer_cast";
        if (of_void)
            groups = to_void;
        report_warning(c, flag, true, groups, loc, common::vspan(&range, 1), {},
                       "cast to '%s' from smaller integer type '%s'",
                       tyname(c, to), tyname(c, from));
        return;
    }
    if (of_enum) {
        flag = of_void ? "void-pointer-to-enum-cast" : "pointer-to-enum-cast";
        diag::next_id = of_void ? "warn_void_pointer_to_enum_cast"
                                : "warn_pointer_to_enum_cast";
        groups = to_enum;
        if (of_void)
            groups = void_to_enum;
    } else if (of_void) {
        flag = "void-pointer-to-int-cast";
        diag::next_id = "warn_void_pointer_to_int_cast";
        groups = void_to_int;
    } else {
        flag = "pointer-to-int-cast";
        diag::next_id = "warn_pointer_to_int_cast";
    }
    report_warning(c, flag, true, groups, loc, common::vspan(&range, 1), {},
                   "cast to smaller integer type '%s' from '%s'", tyname(c, to),
                   tyname(c, from));
}

static uint32_t explicit_cast_build(Context *c, uint32_t n, AstQualifiedType to,
                                    uint32_t loc)
{

    if (node_is_error(c, n))
        return n;
    n = conversion_decay(c, n);
    if (type_is_void(c, to))
        return cast_insert(c, n, ast_type_unqualified(to), AstCastKind::Void);
    if (type_kind(c, to) == AstTypeKind::Union &&
        !type_is_compatible(c, to, node_at(c, n)->ty)) {
        if (!conversion_is_union_target(c, to, n)) {
            diag::Span sp = node_range(c, n);

            report(c, "error", loc, common::vspan(&sp, 1), {},
                   "cast to union type from type '%s' not present in union",
                   tyname(c, node_at(c, n)->ty));
        }
        return cast_insert(c, n, ast_type_unqualified(to), AstCastKind::Union);
    }
    if (type_is_bool_vector(c, to) && type_is_arithmetic(c, node_at(c, n)->ty))
        return conversion_apply(
            c, n, to); /* explicit scalar casts splat the converted boolean */
    if ((type_is_bool_vector(c, to) ||
         type_is_bool_vector(c, node_at(c, n)->ty)) &&
        !type_is_compatible(c, to, node_at(c, n)->ty)) {
        report_error(
            c, loc, "invalid conversion between vector type '%s' and type '%s'",
            tyname(c, to), tyname(c, node_at(c, n)->ty));
        return cast_insert(c, n, ast_type_unqualified(to), AstCastKind::Nop);
    }
    if (type_is_vector(c, to) && type_is_vector(c, node_at(c, n)->ty) &&
        type_at(c, to)->size == type_at(c, node_at(c, n)->ty)->size)
        return cast_insert(c, n, ast_type_unqualified(to), AstCastKind::Nop);
    if (type_is_vector(c, to) != type_is_vector(c, node_at(c, n)->ty) &&
        (type_is_vector(c, to) || type_is_scalar(c, to))) {
        /* GNU: a vector and a scalar of the same size reinterpret the bits */
        uint32_t from = node_rvalue(c, n);

        if (type_size(c, to) != type_size(c, node_at(c, from)->ty) ||
            (!type_is_vector(c, to) && !type_is_arithmetic(c, to) &&
             !type_is_pointer(c, to))) {
            AstQualifiedType vt =
                                 type_is_vector(c, to) ? to : node_at(c, n)->ty,
                             st =
                                 type_is_vector(c, to) ? node_at(c, n)->ty : to;

            report_error(c, loc,
                         "invalid conversion between vector type '%s' and "
                         "%s type '%s' of different size",
                         tyname(c, vt),
                         type_is_integer(c, st) ? "integer" : "scalar",
                         tyname(c, st));
            return cast_insert(
                c, from, ast_type_unqualified(to),
                AstCastKind::
                    Nop); /* the cast's type: no follow-on errors (no code is generated) */
        }
        return cast_insert(c, from, ast_type_unqualified(to),
                           type_is_vector(c, to) ? AstCastKind::Union
                                                 : AstCastKind::VectorBits);
    }
    if (type_is_complex(c, to) ||
        (type_is_complex(c, node_at(c, n)->ty) && type_is_arithmetic(c, to))) {

        if (!type_is_arithmetic(c, node_at(c, n)->ty) &&
            !type_is_complex(c, node_at(c, n)->ty)) {
            report_error(
                c, loc,
                "used type '%s' where arithmetic or pointer type is required",
                tyname(c, node_at(c, n)->ty));
            return n;
        }
        uint32_t r3 =
            conversion_apply(c, node_rvalue(c, n), ast_type_unqualified(to));
        return r3;
    }
    if (!type_is_scalar(c, to) &&
        !type_is_compatible(c, to, node_at(c, n)->ty)) {
        report_error(
            c, loc,
            "used type '%s' where arithmetic or pointer type is required",
            tyname(c, node_at(c, n)->ty));
        return n;
    }
    pointer_integer_cast_check(c, n, to, loc);
    if (type_is_integer(c, node_at(c, n)->ty))
        n = node_rvalue(c, n);
    AstCastKind k =
        conversion_cast_kind(c, node_at(c, n)->ty, ast_type_unqualified(to), n);
    if (k == AstCastKind::None && type_is_scalar(c, to) &&
        !type_is_scalar(c, node_at(c, n)->ty)) {
        diag::Span r2 = node_range(c, n);

        report(
            c, "error", r2.b, common::vspan(&r2, 1), {},
            "operand of type '%s' where arithmetic or pointer type is required",
            tyname(c, node_at(c, n)->ty));
        n = node_integer_new(c, 0, ast_type_unqualified(to), loc);
        node_at(c, n)->flags |= AstNodeFlagError;
        return n;
    }
    if (k == AstCastKind::None) {
        report_error(c, loc, "invalid cast");
        return n;
    }
    if (k == AstCastKind::NullPointer)
        k = cc::AstCastKind::
            IntegerToPointer; /* keep (void *)0 recognisable as a cast */
    uint32_t r = cast_insert(c, n, ast_type_unqualified(to), k);
    node_at(c, r)->loc = loc;
    return r;
}

/* Evaluate and capture only bounds introduced by this type-name. Typedef
   bounds already have their saved value from the declaration. A synthetic
   one-dimensional char array lets the existing VLA cache retain each bound. */
uint32_t vla_bounds_capture(Context *c, AstQualifiedType ty, uint32_t first,
                            uint32_t value, uint32_t loc)
{
    uint32_t effects = 0;

    for (AstQualifiedType t = ty; type_is_pointer(c, t) || type_is_array(c, t);
         t = type_at(c, t)->base) {
        const Ctype *a = type_at(c, t);
        if (a->kind == AstTypeKind::Array && (a->flags & AstTypeFlagVla) &&
            a->n >= first && a->n) {
            uint32_t bound = a->n;
            AstQualifiedType bt =
                type_vla(c, type_basic(AstTypeKind::Char), bound);
            uint32_t fix = node_new(c, AstNodeKind::SizeofVla, c->t_size, loc);

            node_at(c, fix)->a = bound;
            node_at(c, fix)->b = bt;
            node_at(c, fix)->aux =
                1; /* capture the bound before reading the cached size */
            if (effects) {
                effects = node_new_operands(c, AstNodeKind::Comma, c->t_size,
                                            loc, effects, fix);
            } else {
                effects = fix;
            }
        }
    }
    if (!effects)
        return value;
    if (node_at(c, value)->flags & AstNodeFlagLvalue) {
        /* Sequence through the address so a compound literal stays an lvalue,
		   including when a later postfix operator modifies it. */
        AstQualifiedType vt = node_at(c, value)->ty, pt = type_pointer(c, vt);
        uint32_t address =
            node_new_operands(c, AstNodeKind::Address, pt, loc, value, 0);
        uint32_t sequence =
            node_new_operands(c, AstNodeKind::Comma, pt, loc, effects, address);
        uint32_t result = node_new_operands(c, AstNodeKind::Dereference, vt,
                                            loc, sequence, 0);

        node_at(c, result)->flags = node_at(c, value)->flags;
        return result;
    }
    return node_new_operands(c, AstNodeKind::Comma, node_at(c, value)->ty, loc,
                             effects, value);
}

/* (type-name) cast-expression or compound literal; '(' (at loc) is consumed */
static VNOINLINE uint32_t cast_parenthesized_parse(Context *c, uint32_t loc)
{
    {
        uint32_t n = 0, first_bound = c->nnode;
        int e0 = c->errors;
        bool mac = c->previous.flags & pp::PpTokenFlagFromMacro; /* the '(' */

        AstQualifiedType ty = type_name_parse(c);
        bool bad =
            c->errors !=
            e0; /* the type had its error: clang's invalid cast, silent */
        token_expect_match(c, lex::LexTokenRightParen, loc);
        if (token_is(c, lex::LexTokenLeftBrace)) { /* compound literal */
            uint32_t init = 0, s = 0;
            bool st = !c->fn;

            init = initializer_parse(c, &ty, st);
            s = symbol_new(c, AstSymbolKind::Variable, 0, ty, loc);
            c->syms[s].body = init;
            if (st) {
                c->syms[s].sc = AstStorageClass::Static;
            } else {
                c->syms[s].sc = AstStorageClass::Auto;
            }
            if (st)
                c->syms[s].flags |= AstSymbolFlagGlobal | AstSymbolFlagDefined;
            n = node_new_operands(c, AstNodeKind::CompoundLiteral, ty, loc,
                                  init, s);
            node_at(c, n)->flags = AstNodeFlagLvalue;
            return postfix_parse(
                c, vla_bounds_capture(c, ty, first_bound, n, loc));
        }
        {
            uint32_t td = c->tn_tdef, r = 0;

            n = cast_expression_parse(c);
            if (bad) [[unlikely]]
                return node_error_new(c, loc);
            r = explicit_cast_build(c, n, ty, loc);
            /* an explicit cast to a typedef in a body: its name on the node's free b (-Wformat) */
            if (td && c->fn && r != n &&
                node_at(c, r)->op == AstNodeKind::Cast && !node_at(c, r)->b)
                node_at(c, r)->b = td;
            if (mac && r != n && node_at(c, r)->op == AstNodeKind::Cast)
                node_at(c, r)->flags |= AstNodeFlagFromMacro;
            return vla_bounds_capture(c, ty, first_bound, r, loc);
        }
    }
}

/* clang: "(doubl)x", a typo of a type keyword in parentheses before an operand,
   is reported with the keyword and parsed as a cast; '(' is consumed */
static bool cast_is_parenthesized_type_typo(Context *c)
{
    pp::Ptok *t = tok(c);
    uint32_t kw = 0;

    if (t->kind != lex::LexTokenIdentifier || token_keyword(t) ||
        symbol_lookup(c, t->id) ||
        token_peek(c, 1)->kind != lex::LexTokenRightParen)
        return false; /* declared: no peek */
    int k = token_peek(c, 2)->kind;
    if (k != lex::LexTokenIdentifier && k != lex::LexTokenNumber &&
        k != lex::LexTokenCharacter && k != lex::LexTokenLeftParen)
        return false;
    t = tok(c);
    if (!(kw = typo_keyword_find(c, t->id, CcTypoKeywordsType)) ||
        !(keyword_class[keyword_map[kw]] & CcKeywordClassStartsType))
        return false;
    undeclared_report(c, "use of undeclared identifier", t->id, t->loc, true,
                      CcTypoKeywordsType, &kw);
    tok(c)->id = kw;
    return true;
}

uint32_t cast_expression_parse(Context *c)
{
    uint32_t b = tok(c)->loc, n = 0;

    if (port::
            stack_guard_low()) /* every nested expression comes through here */
        report_fatal(c, b, "expression nested too deeply");

    if (token_is(c, lex::LexTokenLeftParen)) {
        /* consumed first: no lookahead token to shift out later */
        next(c);
        if (token_is_type_start(c, tok(c)) ||
            cast_is_parenthesized_type_typo(c))
            n = cast_parenthesized_parse(c, b);
        else
            n = postfix_parse(c, parenthesized_parse(c, b));
    } else {
        return unary(c);
    }
    node_span_set(c, n, b); /* the whole cast expression, for diagnostics */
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

static inline void binary_self_compare_check(Context *c, int op, uint32_t l,
                                             uint32_t r, uint32_t loc)
{
    if (type_is_float(c, node_at(c, l)->ty) ||
        type_is_float(c, node_at(c, r)->ty) ||
        !expression_is_same_reference(c, l, r, 0))
        return;
    expression_self_compare_warn(c, op, l, r, loc);
}

static inline void binary_pointer_compare_check(Context *c, int op, uint32_t l,
                                                uint32_t r)
{
    if (op != lex::LexTokenEqualEqual && op != lex::LexTokenExclamationEqual)
        return;
    if (expression_is_null_pointer_constant(c, r) &&
        !expression_is_null_pointer_constant(c, l))
        expression_null_compare_warn(c, op, l, r);
    else if (expression_is_null_pointer_constant(c, l) &&
             !expression_is_null_pointer_constant(c, r))
        expression_null_compare_warn(c, op, r, l);
}

static inline void binary_range_compare_check(Context *c, uint32_t n,
                                              uint32_t loc)
{
    const Node *x = node_at(c, n);
    Value v{};

    if (x->op != AstNodeKind::Binary ||
        !type_is_integer(c, node_at(c, x->a)->ty) ||
        !type_is_integer(c, node_at(c, x->b)->ty))
        return;
    { /* cheap first: an operand narrower than the comparison (or bool) */
        uint64_t cw = type_size(c, node_at(c, x->a)->ty);
        AstQualifiedType ta = node_at(c, node_without_implicit(c, x->a))->ty,
                         tb = node_at(c, node_without_implicit(c, x->b))->ty;
        bool na =
            type_is_integer(c, ta) &&
            (type_size(c, ta) < cw || type_kind(c, ta) == AstTypeKind::Bool);
        bool nb =
            type_is_integer(c, tb) &&
            (type_size(c, tb) < cw || type_kind(c, tb) == AstTypeKind::Bool);

        if (!na && !nb) [[likely]]
            return;
        if (na && eval(c, x->b, &v) && v.kind == ValueKind::Integer)
            expression_range_compare_warn(c, n, 1, loc);
        else if (nb && eval(c, x->a, &v) && v.kind == ValueKind::Integer)
            expression_range_compare_warn(c, n, 0, loc);
    }
}

static uint32_t binary_parse(Context *c, int minp);

static VNOINLINE uint32_t binary_operators_parse(Context *c, int minp,
                                                 uint32_t l, uint32_t b)
{
    for (;;) {
        int op = tok(c)->kind, p = binary_precedence(op);
        uint32_t loc = 0, r = 0;

        if (!p || p < minp)
            return l;
        bool mac = tok(c)->flags & pp::PpTokenFlagFromMacro;

        loc = tok(c)->loc;
        next(c);
        {
            /* 0 && r, 1 || r: r is not evaluated (no runtime-behaviour warnings) */
            Value cv{};
            bool dead = (op == lex::LexTokenAmpersandAmpersand ||
                         op == lex::LexTokenPipePipe) &&
                        eval(c, l, &cv) && cv.kind == ValueKind::Integer &&
                        (cv.i != 0) == (op == lex::LexTokenPipePipe);

            bool lg = op == lex::LexTokenAmpersandAmpersand ||
                      op == lex::LexTokenPipePipe;

            c->dead += dead;
            c->cnd +=
                lg; /* (a conditional branch: -Wsometimes-uninitialized's filter) */
            r = binary_parse(c, p + 1);
            c->cnd -= lg;
            c->dead -= dead;
        }
        if (node_is_error(c, l) || node_is_error(c, r)) [[unlikely]] {
            l = node_error_new(c, loc);
            if (mac)
                node_at(c, l)->flags |= AstNodeFlagFromMacro;
            node_span_set(c, l, b);
        } else {
            uint32_t l0 = l;

            if ((op == lex::LexTokenAmpersandAmpersand ||
                 op == lex::LexTokenPipePipe) &&
                !mac)
                expression_logical_constant_check(c, op, l, r, loc);
            else if (lex::token_is_comparison(op) && !mac) {
                binary_self_compare_check(c, op, l, r, loc);
                if (type_is_pointer(c, node_at(c, l)->ty) ||
                    type_is_pointer(c, node_at(c, r)->ty) ||
                    type_is_array(c, node_at(c, l)->ty) ||
                    type_is_array(c, node_at(c, r)->ty) ||
                    type_is_function(c, node_at(c, l)->ty) ||
                    type_is_function(c, node_at(c, r)->ty)) [[unlikely]]
                    binary_pointer_compare_check(c, op, l, r);
            }
            expression_runtime_warn(c, op, l, r, loc);
            l = bitint_node_fold(c, binary_build(c, op, l, r, loc));
            if (mac)
                node_at(c, l)->flags |= AstNodeFlagFromMacro;
            node_span_set(c, l, b);
            if (lex::token_is_comparison(op) && !mac &&
                !report_runtime_is_quiet(c))
                binary_range_compare_check(c, l, loc);
            if (op == lex::LexTokenPlus || op == lex::LexTokenMinus ||
                op == lex::LexTokenStar)
                expression_overflow_warn(c, op, l, loc, l0, r);
            else if ((node_at(c, l0)->flags | node_at(c, r)->flags) &
                     AstNodeFlagOverflowReported)
                node_at(c, l)->flags |= AstNodeFlagOverflowReported;
        }
    }
}

static uint32_t binary_parse(Context *c, int minp)
{
    uint32_t b = tok(c)->loc, l = cast_expression_parse(c);
    int p = binary_precedence(tok(c)->kind);

    if (!p || p < minp) [[likely]]
        return l;
    return binary_operators_parse(c, minp, l, b);
}

static VNOINLINE uint32_t conditional_rest_parse(Context *c, uint32_t cnd)
{
    {
        uint32_t loc = tok(c)->loc, a = 0, b = 0;

        Value cv{};

        next(c);
        if (!type_is_bool_vector(c, node_at(c, cnd)->ty))
            cnd = condition_scalar(c, conversion_decay(c, cnd), "conditional");
        int k = eval(c, cnd, &cv) && cv.kind == ValueKind::Integer
                    ? static_cast<int>(cv.i != 0)
                    : -1;
        c->dead += k == 0;
        c->cnd++;
        if (!token_is(c, lex::LexTokenColon))
            a = expr(c);
        else
            report_extension(
                at_token(c, ":"), "gnu-conditional-omitted-operand",
                warning_group_gnu, tok(c)->loc,
                "use of GNU ?: conditional expression extension, omitting "
                "middle operand");
        c->dead -= k == 0;
        token_expect(c, lex::LexTokenColon, "':'");
        c->dead += k == 1;
        b = conditional_parse(c);
        c->cnd--;
        c->dead -= k == 1;
        if (node_is_error(c, cnd) || (a && node_is_error(c, a)) ||
            node_is_error(c, b))
            return node_error_new(c, loc);
        return conditional_build(c, cnd, a, b, loc);
    }
}

uint32_t conditional_parse(Context *c)
{
    uint32_t cnd = binary_parse(c, 1);

    if (!token_is(c, lex::LexTokenQuestion)) [[likely]]
        return cnd;
    {
        uint32_t b = node_range(c, cnd).b, n = conditional_rest_parse(c, cnd);

        node_span_set(c, n, b); /* (clang: a ?: from its condition) */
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

static VNOINLINE uint32_t assignment_rest_parse(Context *c, uint32_t l, int op)
{
    uint32_t loc = tok(c)->loc, r = 0;
    bool mac = tok(c)->flags & pp::PpTokenFlagFromMacro;

    next(c);
    {
        uint32_t pend = c->uv_asg;

        c->uv_asg = 0;
        r = assignment_parse(c);
        if (pend) [[unlikely]] {
            c->syms[pend].flags &= static_cast<uint32_t>(
                ~cc::
                    AstSymbolFlagUninitializedPending); /* (after the right side: "z = z + 1" reads z first) */
            c->uv_asg = 0;
        }
    }
    if (node_is_error(c, l) || node_is_error(c, r))
        return node_error_new(c, loc);
    if (op < 0 && !mac &&
        !(c->previous.flags &
          pp::PpTokenFlagFromMacro)) /* (the right side's last token) */
        expression_self_assign_warn(c, l, r, loc);
    r = assignment_build(c, op < 0 ? 0 : op, l, r, loc);
    if (mac)
        node_at(c, r)->flags |= AstNodeFlagFromMacro;
    return r;
}

uint32_t assignment_parse(Context *c)
{
    uint32_t l = conditional_parse(c);
    int op = assignment_operator(tok(c)->kind);

    if (!op) [[likely]]
        return l;
    return assignment_rest_parse(c, l, op);
}

static VNOINLINE uint32_t comma_rest_parse(Context *c, uint32_t l,
                                           uint32_t begin)
{
    while (token_is(c, lex::LexTokenComma) &&
           !token_is_not_expression_start(c, token_peek(c, 1))) {
        uint32_t loc = tok(c)->loc, r = 0;

        next(c);
        r = assignment_parse(c);
        if (node_is_error(c, l) || node_is_error(c, r)) [[unlikely]] {
            l = node_error_new(c, loc);
            continue;
        }
        unused_value_check(c, l, true);
        unused_set_only_check(
            c, l); /* (a discarded value: clang's IgnoredValueConversions) */
        l = node_new_operands(
            c, AstNodeKind::Comma,
            ast_type_unqualified(node_at(c, conversion_decay(c, r))->ty), loc,
            l, conversion_decay(c, r));
        node_span_set(c, l, begin);
    }
    return l;
}

uint32_t expr(Context *c)
{
    const uint32_t begin = tok(c)->loc;
    uint32_t l = assignment_parse(c);

    if (!token_is(c, lex::LexTokenComma)) [[likely]]
        return l;
    return comma_rest_parse(c, l, begin);
}

/* a constant expression as an int (array sizes, widths, enum values, cases) */
bool constant_expression_parse(Context *c, I128 *v, uint32_t *np)
{

    c->cexpr++;
    uint32_t n = node_rvalue(c, conditional_parse(c));
    c->cexpr--;
    if (np)
        *np = n;
    Value wide{};
    if (type_is_bitint(c, node_at(c, n)->ty) && constant_eval(c, n, &wide) &&
        wide.kind == ValueKind::Bitint) {
        if (wide.ice &&
            bitint_conversion_is_exact(c, &wide, node_at(c, n)->ty,
                                       type_basic(AstTypeKind::Int128))) {
            *v = wide.i;
            return true;
        }
        report_error(c, node_at(c, n)->loc,
                     "wide integer constant is not representable in this "
                     "128-bit constant-expression context");
        *v = 0;
        return false;
    }
    if (!constant_integer(c, n, v)) {
        report_error(c, node_at(c, n)->loc,
                     "expression is not an integer constant expression");
        *v = 0;
        return false;
    }
    return true;
}

} // namespace cc

} // extern "C++"
