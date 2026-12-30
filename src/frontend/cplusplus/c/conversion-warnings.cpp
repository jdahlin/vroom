/* vcc front end: the errors and warnings of implicit conversions, in clang's words */
module;

#include <math.h>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

static void conversion_parameter_note(Context *c);

/* clang's message for a value of type from that cannot become to */
void conversion_invalid_report(Context *c, uint32_t n, AstQualifiedType to)
{
    diag::Span r = node_range(c, n);
    const char *f = tyname(c, node_at(c, n)->ty), *t = tyname(c, to);

    if (node_at(c, n)->flags & AstNodeFlagError)
        return;
    if (c->cv_what == CcConversionContextArgument) {
        report(c, "error", r.b, &r, 1, nullptr, 0,
               "passing '%s' to parameter of incompatible type '%s'", f, t);
        conversion_parameter_note(c);
        return;
    }
    switch (c->cv_what) {
    case CcConversionContextInitializer:
        report(c, "error", c->cv_loc, &r, 1, nullptr, 0,
               "initializing '%s' with an expression of incompatible type '%s'",
               t, f);
        break;
    case CcConversionContextArgument:
        report(c, "error", r.b, nullptr, 0, nullptr, 0,
               "passing '%s' to parameter of incompatible type '%s'", f, t);
        break;
    case CcConversionContextReturn:
        report(
            c, "error", r.b, &r, 1, nullptr, 0,
            "returning '%s' from a function with incompatible result type '%s'",
            f, t);
        break;
    case CcConversionContextAssignment:
        report(c, "error", c->cv_loc, &r, 1, nullptr, 0,
               "assigning to '%s' from incompatible type '%s'", t, f);
        break;
    default:
        report(c, "error", r.b, &r, 1, nullptr, 0,
               "incompatible types in conversion ('%s' to '%s')", f, t);
    }
}

/* "passing argument to parameter 'p' here" for the argument being converted */
static void conversion_parameter_note(Context *c)
{
    const Sym *f = nullptr;
    uint32_t p = 0;

    if (!c->cv_fn || !(f = &c->syms[c->cv_fn])->psyms)
        return;
    p = c->lists[f->psyms - 1 + c->cv_arg];
    if (c->syms[p].name)
        report_note(c, c->syms[p].loc,
                    "passing argument to parameter '%.*s' here",
                    identifier_length(c->syms[p].name),
                    identifier_string(c->syms[p].name));
    else
        report_note(c, c->syms[p].loc, "passing argument to parameter here");
}

/* the source type clang names: an array or function before its decay */
static AstQualifiedType conversion_source_type(Context *c, uint32_t n)
{
    if (node_at(c, n)->op == AstNodeCast &&
        (node_at(c, n)->aux == AstCastArrayDecay ||
         node_at(c, n)->aux == AstCastFunctionDecay))
        return node_at(c, node_at(c, n)->a)->ty;
    return node_at(c, n)->ty;
}

/* "... initializing 'T' with an expression of type 'F'" and the like, per context */
static void conversion_error_report(Context *c, uint32_t n, AstQualifiedType to,
                                    const char *what, const char *flag,
                                    const char *id)
{
    diag::Span r = node_range(c, n);
    const char *f = type_array_name(c, conversion_source_type(c, n)),
               *t = tyname(c, to);
    uint32_t loc = 0;
    if (c->cv_what == CcConversionContextArgument ||
        c->cv_what == CcConversionContextReturn) {
        loc = r.b;
    } else {
        loc = c->cv_loc;
    }
    int bit = 0;
    if (!strcmp(flag, "-Wint-conversion")) {
        bit = 1;
    } else if (!strcmp(flag, "-Wincompatible-pointer-types")) {
        bit = 2;
    } else {
        bit = 4;
    }
    char msg[1024];
    AstQualifiedType ft = node_at(c, n)->ty;
    int op = node_at(c, n)->op;
    /* clang: "; dereference with *" when *n has the target type (a fix-it; vcc: simple operands only) */
    bool dr = bit != 4 && type_is_pointer(c, ft) &&
              type_is_compatible(c, ast_type_unqualified(type_at(c, ft)->base),
                                 ast_type_unqualified(to));
    /* a simple or parenthesized operand takes '*', another '*(' ... ')' */
    bool wrap = dr && !(op == AstNodeVariable || op == AstNodeMember ||
                        op == AstNodeCall || op == AstNodeIndex ||
                        (node_at(c, n)->flags & AstNodeFlagParenthesized) ||
                        (c->paren[n].l | c->paren[n].r));
    /* "; take the address with &" when &n has the target type (an lvalue; vcc: simple operands) */
    bool ad =
        !dr && bit != 4 && type_is_pointer(c, to) &&
        type_is_compatible(c, ast_type_unqualified(ft),
                           ast_type_unqualified(type_at(c, to)->base)) &&
        (op == AstNodeVariable || op == AstNodeMember || op == AstNodeIndex) &&
        (node_at(c, n)->flags & AstNodeFlagLvalue) &&
        !(node_at(c, n)->flags & AstNodeFlagBitfield) &&
        !(op == AstNodeVariable &&
          c->syms[node_at(c, n)->a].sc == AstStorageRegister);
    diag::Fixit fx[2] = {
        {.b = r.b,
         .e = r.b,
         .s = wrap ? "*("
              : dr ? "*"
                   : "&",
         .app = diag::ApplicabilityMaybe},
        {.b = r.e, .e = r.e, .s = ")", .app = diag::ApplicabilityMaybe}};
    const char *h = nullptr;
    if (dr) {
        h = "; dereference with *";
    } else if (ad) {
        h = "; take the address with &";
    } else {
        h = "";
    }
    int nfx = 0;
    if (wrap) {
        nfx = 2;
    } else {
        nfx = static_cast<int>(dr || ad);
    }
    char fl[64];

    if (bit == 1 &&
        dr) { /* clang's tryToFixConversion: "; remove &" before "; dereference with *" */
        uint32_t m = n;

        while (node_at(c, m)->op == AstNodeCast && !c->span[m].e)
            m = node_at(c, m)->a;
        if (!type_is_pointer(c, to) && node_at(c, m)->op == AstNodeAddress &&
            type_is_compatible(
                c, ast_type_unqualified(node_at(c, node_at(c, m)->a)->ty),
                ast_type_unqualified(to)))
            h = "; remove &",
            fx[0] = VCC_LITERAL(diag::Fixit, node_range_bare(c, m).b,
                                node_range_bare(c, m).b + 1, "",
                                diag::ApplicabilityMaybe),
            nfx = 1;
    }
    snprintf(fl, sizeof fl, "%s [%s", h, flag);

    switch (c->cv_what) {
    case CcConversionContextInitializer:
        snprintf(msg, sizeof msg,
                 "%s initializing '%s' with an expression of type '%s'%s]",
                 what, t, f, fl);
        break;
    case CcConversionContextArgument:
        snprintf(msg, sizeof msg,
                 "%s passing '%s' to parameter of type '%s'%s]", what, f, t,
                 fl);
        break;
    case CcConversionContextReturn:
        snprintf(msg, sizeof msg,
                 "%s returning '%s' from a function with result type '%s'%s]",
                 what, f, t, fl);
        break;
    default:
        snprintf(msg, sizeof msg, "%s assigning to '%s' from '%s'%s]", what, t,
                 f, fl);
    }
    static constexpr const char *const ipt[] = {"incompatible-pointer-types",
                                                nullptr};

    if (c->o->conv_warn & bit) {
        /* -Wno-error=...: clang's warning (the message without its flag, which diag::warning_report adds) */
        char *b = strrchr(msg, '[');

        const char *const *groups = nullptr;
        if (bit == 4) {
            groups = ipt;
        } else {
            groups = nullptr;
        }
        if (diag::warning_error_named(pp::diagnostics(c->p), flag + 2,
                                      groups) == 1)
            goto err; /* -Werror= again: clang's own error (no "-Werror,") */
        if (b && b > msg)
            b[-1] = 0;
        diag::next_id = id;
        if (report_warning(c, flag + 2, true, bit == 4 ? ipt : nullptr, loc, &r,
                           1, fx, nfx, "%s", msg) &&
            c->cv_what == CcConversionContextArgument)
            conversion_parameter_note(c);
        diag::next_id = nullptr;
        return;
    }
err:
    diag::next_id = id;
    report(c, "error", loc, &r, 1, fx, nfx, "%s", msg);
    diag::next_id = nullptr;
    c->nconv++;
    if (c->cv_what == CcConversionContextArgument)
        conversion_parameter_note(c);
}

/* pointee types that clang's -Wincompatible-pointer-types accepts: compatible once
   qualifiers (at every level) and integer signedness are ignored, or one is void */
static bool conversion_pointer_target_is_ok_nested(Context *c,
                                                   AstQualifiedType a,
                                                   AstQualifiedType b, bool top)
{
    int ka = 0, kb = 0;

    a = ast_type_unqualified(a), b = ast_type_unqualified(b);
    ka = type_kind(c, a), kb = type_kind(c, b);
    if (type_is_compatible(c, a, b) ||
        (top && (ka == AstTypeVoid || kb == AstTypeVoid)))
        return true;
    if ((type_at(c, a)->flags ^ type_at(c, b)->flags) & AstTypeFlagAtomic)
        return false;
    if (ka == AstTypePointer && kb == AstTypePointer)
        return conversion_pointer_target_is_ok_nested(
            c, type_at(c, a)->base, type_at(c, b)->base, false);
    if (top && (type_is_integer(c, a) || ka == AstTypeEnum) &&
        (type_is_integer(c, b) || kb == AstTypeEnum))
        return type_size(c, a) ==
               type_size(
                   c,
                   b); /* -Wpointer-sign (a warning; only the pointee itself) */
    if (ka == AstTypeArray && kb == AstTypeArray)
        return conversion_pointer_target_is_ok_nested(
            c, type_at(c, a)->base, type_at(c, b)->base, false);
    return false;
}

static bool conversion_pointer_target_is_ok(Context *c, AstQualifiedType a,
                                            AstQualifiedType b)
{
    return conversion_pointer_target_is_ok_nested(c, a, b, true);
}

/* -Wincompatible-pointer-types-discards-qualifiers: the pointee loses const/volatile/restrict */
/* const char ** from char **: the levels below the pointee differ in qualifiers (clang's
   IncompatibleNestedPointerQualifiers: the types otherwise the same) */
static bool conversion_nested_qualifiers_differ(Context *c, AstQualifiedType a,
                                                AstQualifiedType b)
{
    bool d = false;

    while (type_is_pointer(c, a) && type_is_pointer(c, b)) {
        a = type_at(c, a)->base, b = type_at(c, b)->base;
        d |= (ast_type_qualifiers(a) & AstQualifierMask) !=
             (ast_type_qualifiers(b) & AstQualifierMask);
    }
    return d && type_is_compatible(c, ast_type_unqualified(a),
                                   ast_type_unqualified(b));
}

/* a warning about the implicit conversion of n to to, in clang's words for the context */
static void conv_warn(Context *c, uint32_t n, AstQualifiedType to,
                      const char *flag, const char *const *g, const char *what)
{
    diag::Span r = node_range(c, n);
    const char *f = type_array_name(c, conversion_source_type(c, n)),
               *t = tyname(c, to);
    uint32_t loc = 0;
    if (c->cv_what == CcConversionContextArgument ||
        c->cv_what == CcConversionContextReturn) {
        loc = r.b;
    } else {
        loc = c->cv_loc;
    }
    bool on = false;

    switch (c->cv_what) {
    case CcConversionContextInitializer:
        on = report_warning(
            c, flag, true, g, loc, &r, 1, nullptr, 0,
            "initializing '%s' with an expression of type '%s' %s", t, f, what);
        break;
    case CcConversionContextArgument:
        on = report_warning(c, flag, true, g, loc, &r, 1, nullptr, 0,
                            "passing '%s' to parameter of type '%s' %s", f, t,
                            what);
        break;
    case CcConversionContextReturn:
        on = report_warning(
            c, flag, true, g, loc, &r, 1, nullptr, 0,
            "returning '%s' from a function with result type '%s' %s", f, t,
            what);
        break;
    default:
        on = report_warning(c, flag, true, g, loc, &r, 1, nullptr, 0,
                            "assigning to '%s' from '%s' %s", t, f, what);
    }
    if (on && c->cv_what == CcConversionContextArgument)
        conversion_parameter_note(c);
}

static void conversion_qualifiers_discarded_report(Context *c, uint32_t n,
                                                   AstQualifiedType to,
                                                   bool nested)
{
    static constexpr const char *const g[] = {"incompatible-pointer-types",
                                              nullptr};

    const char *what = nullptr;
    if (nested) {
        what = "discards qualifiers in nested pointer types";
    } else {
        what = "discards qualifiers";
    }
    conv_warn(c, n, to, "incompatible-pointer-types-discards-qualifiers", g,
              what);
}

/* clang's implicit-conversion errors (int-conversion, incompatible pointer types) */
uint32_t conversion_check(Context *c, uint32_t n, AstQualifiedType to)
{
    AstQualifiedType from = node_at(c, n)->ty;

    if (node_at(c, n)->flags & AstNodeFlagError)
        return n;
    if (type_is_pointer(c, to) &&
        (type_is_integer(c, from) || type_kind(c, from) == AstTypeEnum) &&
        !expression_is_null_pointer_constant(c, n) &&
        type_kind(c, from) != AstTypeBool) {
        conversion_error_report(
            c, n, to, "incompatible integer to pointer conversion",
            "-Wint-conversion", "ext_typecheck_convert_int_pointer");
    } else if ((type_is_integer(c, to) || type_kind(c, to) == AstTypeEnum) &&
               type_kind(c, to) != AstTypeBool && type_is_pointer(c, from)) {
        conversion_error_report(
            c, n, to, "incompatible pointer to integer conversion",
            "-Wint-conversion", "ext_typecheck_convert_pointer_int");
    } else if (type_is_pointer(c, to) && type_is_pointer(c, from) &&
               !(type_at(c, to)->flags & AstTypeFlagBlock) &&
               !(type_at(c, from)->flags & AstTypeFlagBlock) &&
               !conversion_pointer_target_is_ok(c, type_at(c, to)->base,
                                                type_at(c, from)->base)) {
        if (type_is_function(c, type_at(c, to)->base) &&
            type_is_function(c, type_at(c, from)->base))
            conversion_error_report(
                c, n, to, "incompatible function pointer types",
                "-Wincompatible-function-pointer-types",
                "ext_typecheck_convert_incompatible_function_pointer");
        else
            conversion_error_report(
                c, n, to, "incompatible pointer types",
                "-Wincompatible-pointer-types",
                "ext_typecheck_convert_incompatible_pointer");
    } else {
        if (type_is_pointer(c, to) && type_is_pointer(c, from) &&
            !type_is_function(c, type_at(c, to)->base) &&
            !type_is_function(c, type_at(c, from)->base) &&
            (ast_type_qualifiers(type_at(c, from)->base) &
             ~ast_type_qualifiers(type_at(c, to)->base) & AstQualifierMask))
            conversion_qualifiers_discarded_report(c, n, to, false);
        else if (type_is_pointer(c, to) && type_is_pointer(c, from) &&
                 conversion_nested_qualifiers_differ(c, type_at(c, to)->base,
                                                     type_at(c, from)->base))
            conversion_qualifiers_discarded_report(c, n, to, true);
        else if (type_is_pointer(c, to) && type_is_pointer(c, from) &&
                 type_is_integer(c, type_at(c, to)->base) &&
                 type_is_integer(c, type_at(c, from)->base) &&
                 !type_is_compatible(
                     c, ast_type_unqualified(type_at(c, to)->base),
                     ast_type_unqualified(type_at(c, from)->base))) {
            static constexpr const char *const g[] = {"pointer-sign", nullptr};

            conv_warn(c, n, to, "pointer-sign", g,
                      "converts between pointers to integer types with "
                      "different sign");
        }
        return n;
    }
    node_at(c, n)->flags |=
        AstNodeFlagError; /* no second message from convert */
    return n;
}

/* the bits of v as clang's IntRange of a constant: width, non-negative */
static int conversion_integer_range(I128 v, bool *nn)
{
    int w = 0;

    *nn = v >= 0;
    if (v < 0)
        v = ~v, w = 1;
    while (v)
        w++, v >>= 1;
    return w;
}

/* APFloat::toString(prec, padding 3, truncate zeros) of v */
static void conversion_float_format(char *o, double v, int prec)
{
    char b[64], dg[32];
    int nd = 0, e10 = 0, k = 0, exp = 0;

    if (v < 0)
        o[k++] = '-', v = -v;
    snprintf(b, sizeof b, "%.*e", prec - 1, v);
    for (const char *q = b; *q && *q != 'e'; q++)
        if (*q >= '0' && *q <= '9')
            dg[nd++] = *q;
    e10 = atoi(strchr(b, 'e') + 1);
    while (nd > 1 && dg[nd - 1] == '0')
        nd--;
    exp = e10 - (nd - 1); /* value = digits * 10^exp */
    {
        bool sci = false;
        int msd = exp + nd - 1;

        if (exp >= 0)
            sci = exp > 3 || nd + exp > prec;
        else
            sci = msd < 0 && -msd > 3;
        if (sci) {
            o[k++] = dg[0], o[k++] = '.';
            if (nd == 1)
                o[k++] = '0';
            for (int i = 1; i < nd; i++)
                o[k++] = dg[i];
            int selected = 0;
            if (msd < 0) {
                selected = -msd;
            } else {
                selected = msd;
            }
            int selected_2 = 0;
            if (msd >= 0) {
                selected_2 = '+';
            } else {
                selected_2 = '-';
            }
            k += sprintf(o + k, "E%c%d", selected_2, selected);
        } else if (exp >= 0) {
            for (auto entry : common::vspan(dg, nd))
                o[k++] = entry;
            for (int i = 0; i < exp; i++)
                o[k++] = '0';
        } else if (nd + exp > 0) {
            for (int i = 0; i < nd; i++) {
                if (i == nd + exp)
                    o[k++] = '.';
                o[k++] = dg[i];
            }
        } else {
            o[k++] = '0', o[k++] = '.';
            for (int i = 0; i < -(nd + exp); i++)
                o[k++] = '0';
            for (auto entry : common::vspan(dg, nd))
                o[k++] = entry;
        }
    }
    o[k] = 0;
}

/* -Wliteral-conversion: a floating literal (or its negation) converted to an integer type */
static void conversion_literal_check(Context *c, uint32_t n,
                                     AstQualifiedType to)
{
    uint32_t e = n, lit = 0;
    double v = NAN, t = 0.0;
    char vs[64], ts[48];
    const char *what = nullptr;

    while (node_at(c, e)->op == AstNodeCast && !c->span[e].e &&
           node_at(c, e)->a)
        e = node_at(c, e)->a;
    lit = node_at(c, e)->op == AstNodeUnary &&
                  node_at(c, e)->aux == lex::LexTokenMinus
              ? node_at(c, e)->a
              : e;
    if (node_at(c, lit)->op != AstNodeFloatNumber ||
        type_is_float128(c, node_at(c, lit)->ty) ||
        type_size(c, node_at(c, lit)->ty) > 8)
        return;
    v = c->fpool[node_at(c, lit)->a];
    if (lit != e)
        v = -v;
    t = trunc(v);
    if (type_kind(c, to) == AstTypeBool) {
        if (v == 0 || v == 1)
            return;
        const char *selected = nullptr;
        if (v != 0) {
            selected = "true";
        } else {
            selected = "false";
        }
        snprintf(ts, sizeof ts, "%s", selected);
    } else {
        int w = static_cast<int>(type_integer_bits(c, to));
        bool sg = type_is_signed(c, to);
        double lo = sg ? -ldexp(1, w - 1) : 0,
               hi = sg ? ldexp(1, w - 1) : ldexp(1, w);

        if (!(t >= lo && t < hi))
            what = "out of range";
        else if (t == v)
            return;
        else
            snprintf(ts, sizeof ts, "%.0f", t == 0 ? 0.0 : t);
    }
    {
        diag::Span r[2] = {
            {.b = c->cv_what == CcConversionContextArgument ? c->cv_callee
                                                            : c->cv_loc,
             .e = 0},
            {.b = node_at(c, e)->loc,
             .e = pp::token_end_find(c->p, node_at(c, lit)->loc)}};

        r[0].e = pp::token_end_find(c->p, r[0].b);
        if (what) {
            report_warning(c, "literal-conversion", true,
                           warning_group_conversion, r[1].b, r, 2, nullptr, 0,
                           "implicit conversion of out of range value from "
                           "'%s' to '%s' is undefined",
                           tyname(c, node_at(c, lit)->ty), tyname(c, to));
            return;
        }
        conversion_float_format(
            vs, v, type_size(c, node_at(c, lit)->ty) == 4 ? 8 : 16);
        report_warning(
            c, "literal-conversion", true, warning_group_conversion, r[1].b, r,
            2, nullptr, 0,
            "implicit conversion from '%s' to '%s' changes value from %s to %s",
            tyname(c, node_at(c, lit)->ty), tyname(c, to), vs, ts);
    }
}

/* -Wconstant-conversion: integer constant n converted to the narrower integer to */

/* n's value depends on a __builtin_(dynamic_)object_size whose object vcc does not
   know (folded to (size_t)-1 or 0, which clang leaves to code generation) */
static bool conversion_object_size_is_unknown(Context *c, uint32_t n, int depth)
{
    const Node *x = node_at(c, n);
    I128 sz = 0;
    Value mode{};

    if (!n || depth > 32)
        return false;
    switch (x->op) {
    case AstNodeBuiltin:
        if (x->aux != CcBuiltinObjectSize &&
            x->aux != CcBuiltinDynamicObjectSize)
            return false;
        return x->c != 2 || !eval(c, c->lists[x->b + 1], &mode) ||
               mode.kind != CcValueInteger ||
               !builtin_object_size(c, c->lists[x->b],
                                    static_cast<unsigned>(mode.i), &sz);
    case AstNodeCast:
    case AstNodeUnary:
        return conversion_object_size_is_unknown(c, x->a, depth + 1);
    case AstNodeBinary:
        return conversion_object_size_is_unknown(c, x->a, depth + 1) ||
               conversion_object_size_is_unknown(c, x->b, depth + 1);
    case AstNodeConditional:
        return conversion_object_size_is_unknown(c, x->a, depth + 1) ||
               conversion_object_size_is_unknown(c, x->b, depth + 1) ||
               conversion_object_size_is_unknown(c, x->c, depth + 1);
    default:
        return false;
    }
}

void conversion_constant_check(Context *c, uint32_t n, AstQualifiedType to)
{
    AstQualifiedType from = node_at(c, n)->ty;
    Value cv{};
    int tw = 0, sw = 0, lw = 0;
    bool tnn = false, lnn = false, deferred = false;
    I128 v = 0, t = 0;

    if (node_at(c, n)->op == AstNodeConditional && node_at(c, n)->b &&
        node_at(c, n)
            ->c) { /* clang: each arm (the taken one), in its own type */
        Value cc0{};
        int k0 = 0, k1 = 2;

        if (eval(c, node_at(c, n)->a, &cc0) && cc0.kind == CcValueInteger)
            k0 = cc0.i == 0, k1 = k0 + 1;
        for (int k = k0; k < k1; k++) {
            uint32_t e = 0;
            if (k) {
                e = node_at(c, n)->c;
            } else {
                e = node_at(c, n)->b;
            }

            while (node_at(c, e)->op == AstNodeCast && !c->span[e].e &&
                   node_at(c, e)->a)
                e = node_at(c, e)->a;
            conversion_constant_check(c, e, to);
        }
        return;
    }
    if (node_at(c, n)->op ==
        AstNodeComma) { /* clang: the right operand, at the comma */
        uint32_t sl = c->cv_loc;
        uint8_t sw2 = c->cv_what;

        c->cv_loc = node_at(c, n)->loc,
        c->cv_what = CcConversionContextInitializer;
        conversion_constant_check(c, node_at(c, n)->b, to);
        c->cv_loc = sl, c->cv_what = sw2;
        return;
    }
    if (type_is_integer(c, to) && type_is_float(c, from) &&
        !c->unevaluated) { /* (immediate: also in dead code) */
        conversion_literal_check(c, n, to);
        return;
    }
    if (!type_is_integer(c, to) || !type_is_integer(c, from) ||
        type_kind(c, to) == AstTypeBool || type_kind(c, from) == AstTypeBool ||
        c->unevaluated || !eval(c, n, &cv) || cv.kind != CcValueInteger)
        return;
    tw = static_cast<int>(type_integer_bits(c, to)),
    sw = static_cast<int>(type_integer_bits(c, from));
    if (tw >= sw || tw > 64)
        return;
    /* clang: __builtin_object_size of an unknown object is no constant here (its
	   evaluator leaves it to code generation): no -Wconstant-conversion for the
	   (size_t)-1 or what arithmetic makes of it, nouveau's __member_size(p) /
	   sizeof(*p); a known size warns as any constant */
    if (conversion_object_size_is_unknown(c, n, 0))
        return;
    tnn = !type_is_signed(c, to);
    v = cv.i;
    if (!type_is_signed(c, from) && sw <= 64)
        v = static_cast<I128>(static_cast<uint64_t>(v) &
                              (sw == 64 ? ~0ull : (1ull << sw) - 1));
    lw = conversion_integer_range(v, &lnn);
    if (lw > tw &&
        c->dead) /* clang's DiagRuntimeBehavior: not in unreachable code */
        return;
    if (lw > tw) /* (crange counts a negative range's sign bit) */
        deferred = true;
    else if (lw == tw && !tnn && lnn && type_is_signed(c, from)) {
        /* clang's isSameWidthConstantConversion: not a hex/octal literal, not a char in braces */
        uint32_t e = n;

        while (node_at(c, e)->op == AstNodeCast && !c->span[e].e &&
               node_at(c, e)->a)
            e = node_at(c, e)->a;
        uint32_t b = node_range(c, e).b;
        int ch = 0;

        while ((ch = pp::location_char(c->p, b)) == '(' || ch == ' ' ||
               ch == '\t')
            b++;
        if ((node_at(c, e)->op == AstNodeNumber
                 ? (node_at(c, e)->aux & AstNumberRadix)
                 : ch == '0') ||
            ((type_kind(c, to) == AstTypeChar ||
              type_kind(c, to) == AstTypeSignedChar) &&
             pp::location_char(c->p, c->cv_loc) == '{'))
            return;
        deferred = false;
    } else
        return;
    t = static_cast<I128>(static_cast<uint64_t>(v) &
                          (tw == 64 ? ~0ull : (1ull << tw) - 1));
    if (!tnn && (t >> (tw - 1)) & 1)
        t -= static_cast<I128>(1) << tw;
    if (t == v)
        return;
    {
        uint32_t cl = 0;
        if (c->cv_what == CcConversionContextArgument) {
            cl = c->cv_callee;
        } else {
            cl = c->cv_loc;
        }
        diag::Span r[2] = {{.b = cl, .e = pp::token_end_find(c->p, cl)},
                           node_range_bare(c, n)};
        uint32_t at = r[1].b;
        char msg[112];

        while (pp::location_char(c->p, at) == '(' ||
               pp::location_char(c->p, at) == ' ') /* clang: (v) at v */
            at++;

        snprintf(msg, sizeof msg,
                 "implicit conversion from '%s' to '%s' changes value from "
                 "%lld to %lld",
                 tyname(c, from), tyname(c, to), static_cast<long long>(v),
                 static_cast<long long>(t));
        std::array<char, 48> vs;

        snprintf(vs.data(), sizeof vs, "%lld",
                 static_cast<long long>(
                     v)); /* (clang: "expanded from macro" at the constant) */
        if (deferred && c->fn && !c->defer_rt) {
            diag::next_id = "warn_impcast_integer_precision_constant";
            report_runtime_defer(
                c, "constant-conversion", warning_group_conversion, at, r, 2,
                vs.data(), static_cast<uint32_t>(strlen(vs.data())), "%s", msg);
            diag::next_id = nullptr;
            return;
        }
        {
            diag::Record *d = nullptr;

            diag::next_id = "warn_impcast_integer_precision_constant";
            d = report_warning_begin(c, "constant-conversion", true,
                                     warning_group_conversion, at, "%s", msg);
            diag::next_id = nullptr;

            if (d) {
                diag::record_label_add(pp::diagnostics(c->p), d, r[0].b, r[0].e,
                                       nullptr);
                diag::record_label_add(pp::diagnostics(c->p), d, r[1].b, r[1].e,
                                       nullptr);
                diag::record_macro_set(
                    d, vs.data(), static_cast<uint32_t>(strlen(vs.data())));
                diag::record_emit(pp::diagnostics(c->p), d);
            }
        }
    }
}

/* -Wbitfield-constant-conversion: constant v stored in bit-field f; at the
   operator op (an assignment), or at v (0: an initializer) */
void conversion_bitfield_constant_check(Context *c, const Field *f, uint32_t v,
                                        uint32_t op)
{
    static constexpr const char *const g[] = {"bitfield-constant-conversion",
                                              "constant-conversion",
                                              "conversion", nullptr};
    Value cv{};
    int w = f->width;
    bool sg = type_is_signed(c, f->ty);
    I128 x = 0, t = 0;

    if (type_kind(c, f->ty) == AstTypeBool ||
        !type_is_integer(c, node_at(c, v)->ty) ||
        type_kind(c, node_at(c, v)->ty) == AstTypeBool || w <= 0 || w > 64 ||
        c->unevaluated || !eval(c, v, &cv) || cv.kind != CcValueInteger)
        return;
    x = cv.i;
    if (!type_is_signed(c, node_at(c, v)->ty) &&
        type_size(c, node_at(c, v)->ty) <= 8)
        x = static_cast<I128>(
            static_cast<uint64_t>(x) &
            (type_size(c, node_at(c, v)->ty) == 8
                 ? ~0ull
                 : (1ull << type_size(c, node_at(c, v)->ty) * 8) - 1));
    t = static_cast<I128>(static_cast<uint64_t>(x) &
                          (w == 64 ? ~0ull : (1ull << w) - 1));
    if (sg && (t >> (w - 1)) & 1)
        t -= static_cast<I128>(1) << w;
    if (t == x || (!sg && x < 0 && x >= -(static_cast<I128>(1) << (w - 1))))
        return;
    {
        diag::Span r[1] = {node_range(c, v)};
        uint32_t at = 0;
        if (op) {
            at = op;
        } else {
            at = r[0].b;
        }
        bool one = sg && w == 1 && x == 1;

        uint32_t selected = 0;
        if (op) {
            selected = 1;
        } else {
            selected = 0;
        }
        diag::Info d = {.what = "warning",
                        .loc = at,
                        .r = op ? r : nullptr,
                        .nr = op ? 1 : 0,
                        .fx = nullptr,
                        .nfx = 0,
                        .ms = op ? "=" : nullptr,
                        .mlen = selected};

        diag::warning_report(
            pp::diagnostics(c->p),
            one ? "single-bit-bitfield-constant-conversion"
                : "bitfield-constant-conversion",
            true, one ? g : g + 1, &d,
            "implicit truncation from '%s' to %s changes value "
            "from %lld to %lld",
            tyname(c, node_at(c, v)->ty),
            one ? "a one-bit wide bit-field" : "bit-field",
            static_cast<long long>(x), static_cast<long long>(t));
    }
}

/* clang spells the array type of this warning without the space: 'int[4]' */
const char *type_array_name(Context *c, AstQualifiedType t)
{
    const char *s = tyname(c, t), *sp = strstr(s, " [");
    char *o = nullptr;

    if (!sp)
        return s;
    o = static_cast<char *>(heap_allocate(c, strlen(s) + 1));
    memcpy(o, s, static_cast<size_t>(sp - s));
    strcpy(o + (sp - s), sp + 1);
    return o;
}

/* clang's DiagRuntimeBehavior: nothing in unevaluated operands and constant expressions, and in a
   function nothing in code its CFG finds unreachable (at file scope a dead ?: branch still warns) */
bool report_runtime_is_quiet(const Context *c)
{
    return c->unevaluated || c->cexpr || (c->dead && c->fn);
}

void format_i128(char *b, size_t n, I128 v)
{
    char t[48];
    int k = 0;
    U128 u = 0;
    if (v < 0) {
        u = static_cast<U128>(0) - static_cast<U128>(v);
    } else {
        u = static_cast<U128>(v);
    }

    do
        t[static_cast<size_t>(k++)] =
            static_cast<char>('0' + static_cast<int>(u % 10)),
        u /= 10;
    while (u);
    if (v < 0)
        t[static_cast<size_t>(k++)] = '-';
    for (int i = 0; i < k && static_cast<size_t>(i) + 1 < n; i++)
        b[i] = t[static_cast<size_t>(k - 1 - i)];
    size_t selected = 0;
    if (static_cast<size_t>(k) < n) {
        selected = static_cast<size_t>(k);
    } else {
        selected = n - 1;
    }
    b[selected] = 0;
}

/* plain 'char' in a range help: its sign is the target's, so the warning may be one target's only */
const char *conversion_char_signedness(Context *c, AstQualifiedType t)
{
    if (type_kind(c, t) != AstTypeChar)
        return "";
    if (c->o->target == pp::PpDarwin) {
        return " (plain 'char' is signed on Apple and "
               "x86, unsigned on Arm and RISC-V Linux)";
    }
    return " (plain 'char' is unsigned on Arm and "
           "RISC-V Linux, signed on Apple and x86)";
}

} // namespace cc

} // extern "C++"
