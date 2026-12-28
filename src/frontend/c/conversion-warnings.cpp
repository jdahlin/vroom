/* vcc front end: the errors and warnings of implicit conversions, in clang's words */
#include <array>
#include "common/literal.h"
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

static void conversion_parameter_note(cc::Context *c);

/* clang's message for a value of type from that cannot become to */
CC_PRIVATE void conversion_invalid_report(cc::Context *c, uint32_t n,
                                          cc::AstQualifiedType to)
{
    diag::Span r = cc::node_range(c, n);
    const char *f = cc::tyname(c, cc::node_at(c, n)->ty),
               *t = cc::tyname(c, to);

    if (cc::node_at(c, n)->flags & cc::AstNodeFlagError)
        return;
    if (c->cv_what == cc::CcConversionContextArgument) {
        cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                   "passing '%s' to parameter of incompatible type '%s'", f, t);
        cc::conversion_parameter_note(c);
        return;
    }
    switch (c->cv_what) {
    case cc::CcConversionContextInitializer:
        cc::report(
            c, "error", c->cv_loc, &r, 1, nullptr, 0,
            "initializing '%s' with an expression of incompatible type '%s'", t,
            f);
        break;
    case cc::CcConversionContextArgument:
        cc::report(c, "error", r.b, nullptr, 0, nullptr, 0,
                   "passing '%s' to parameter of incompatible type '%s'", f, t);
        break;
    case cc::CcConversionContextReturn:
        cc::report(
            c, "error", r.b, &r, 1, nullptr, 0,
            "returning '%s' from a function with incompatible result type '%s'",
            f, t);
        break;
    case cc::CcConversionContextAssignment:
        cc::report(c, "error", c->cv_loc, &r, 1, nullptr, 0,
                   "assigning to '%s' from incompatible type '%s'", t, f);
        break;
    default:
        cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                   "incompatible types in conversion ('%s' to '%s')", f, t);
    }
}

/* "passing argument to parameter 'p' here" for the argument being converted */
static void conversion_parameter_note(cc::Context *c)
{
    const cc::Sym *f = nullptr;
    uint32_t p = 0;

    if (!c->cv_fn || !(f = &c->syms[c->cv_fn])->psyms)
        return;
    p = c->lists[f->psyms - 1 + c->cv_arg];
    if (c->syms[p].name)
        cc::report_note(c, c->syms[p].loc,
                        "passing argument to parameter '%.*s' here",
                        cc::identifier_length(c->syms[p].name),
                        cc::identifier_string(c->syms[p].name));
    else
        cc::report_note(c, c->syms[p].loc,
                        "passing argument to parameter here");
}

/* the source type clang names: an array or function before its decay */
static cc::AstQualifiedType conversion_source_type(cc::Context *c, uint32_t n)
{
    if (cc::node_at(c, n)->op == cc::AstNodeCast &&
        (cc::node_at(c, n)->aux == cc::AstCastArrayDecay ||
         cc::node_at(c, n)->aux == cc::AstCastFunctionDecay))
        return cc::node_at(c, cc::node_at(c, n)->a)->ty;
    return cc::node_at(c, n)->ty;
}

/* "... initializing 'T' with an expression of type 'F'" and the like, per context */
static void conversion_error_report(cc::Context *c, uint32_t n,
                                    cc::AstQualifiedType to, const char *what,
                                    const char *flag, const char *id)
{
    diag::Span r = cc::node_range(c, n);
    const char *f = cc::type_array_name(c, cc::conversion_source_type(c, n)),
               *t = cc::tyname(c, to);
    uint32_t loc = 0;
    if (c->cv_what == cc::CcConversionContextArgument ||
        c->cv_what == cc::CcConversionContextReturn) {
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
    cc::AstQualifiedType ft = cc::node_at(c, n)->ty;
    int op = cc::node_at(c, n)->op;
    /* clang: "; dereference with *" when *n has the target type (a fix-it; vcc: simple operands only) */
    bool dr = bit != 4 && cc::type_is_pointer(c, ft) &&
              cc::type_is_compatible(
                  c, cc::ast_type_unqualified(cc::type_at(c, ft)->base),
                  cc::ast_type_unqualified(to));
    /* a simple or parenthesized operand takes '*', another '*(' ... ')' */
    bool wrap =
        dr && !(op == cc::AstNodeVariable || op == cc::AstNodeMember ||
                op == cc::AstNodeCall || op == cc::AstNodeIndex ||
                (cc::node_at(c, n)->flags & cc::AstNodeFlagParenthesized) ||
                (c->paren[n].l | c->paren[n].r));
    /* "; take the address with &" when &n has the target type (an lvalue; vcc: simple operands) */
    bool ad = !dr && bit != 4 && cc::type_is_pointer(c, to) &&
              cc::type_is_compatible(
                  c, cc::ast_type_unqualified(ft),
                  cc::ast_type_unqualified(cc::type_at(c, to)->base)) &&
              (op == cc::AstNodeVariable || op == cc::AstNodeMember ||
               op == cc::AstNodeIndex) &&
              (cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue) &&
              !(cc::node_at(c, n)->flags & cc::AstNodeFlagBitfield) &&
              !(op == cc::AstNodeVariable &&
                c->syms[cc::node_at(c, n)->a].sc == cc::AstStorageRegister);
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

        while (cc::node_at(c, m)->op == cc::AstNodeCast && !c->span[m].e)
            m = cc::node_at(c, m)->a;
        if (!cc::type_is_pointer(c, to) &&
            cc::node_at(c, m)->op == cc::AstNodeAddress &&
            cc::type_is_compatible(
                c,
                cc::ast_type_unqualified(
                    cc::node_at(c, cc::node_at(c, m)->a)->ty),
                cc::ast_type_unqualified(to)))
            h = "; remove &",
            fx[0] = VCC_LITERAL(diag::Fixit, cc::node_range_bare(c, m).b,
                                cc::node_range_bare(c, m).b + 1, "",
                                diag::ApplicabilityMaybe),
            nfx = 1;
    }
    snprintf(fl, sizeof fl, "%s [%s", h, flag);

    switch (c->cv_what) {
    case cc::CcConversionContextInitializer:
        snprintf(msg, sizeof msg,
                 "%s initializing '%s' with an expression of type '%s'%s]",
                 what, t, f, fl);
        break;
    case cc::CcConversionContextArgument:
        snprintf(msg, sizeof msg,
                 "%s passing '%s' to parameter of type '%s'%s]", what, f, t,
                 fl);
        break;
    case cc::CcConversionContextReturn:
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
        if (cc::report_warning(c, flag + 2, true, bit == 4 ? ipt : nullptr, loc,
                               &r, 1, fx, nfx, "%s", msg) &&
            c->cv_what == cc::CcConversionContextArgument)
            cc::conversion_parameter_note(c);
        diag::next_id = nullptr;
        return;
    }
err:
    diag::next_id = id;
    cc::report(c, "error", loc, &r, 1, fx, nfx, "%s", msg);
    diag::next_id = nullptr;
    c->nconv++;
    if (c->cv_what == cc::CcConversionContextArgument)
        cc::conversion_parameter_note(c);
}

/* pointee types that clang's -Wincompatible-pointer-types accepts: compatible once
   qualifiers (at every level) and integer signedness are ignored, or one is void */
static bool conversion_pointer_target_is_ok_nested(cc::Context *c,
                                                   cc::AstQualifiedType a,
                                                   cc::AstQualifiedType b,
                                                   bool top)
{
    int ka = 0, kb = 0;

    a = cc::ast_type_unqualified(a), b = cc::ast_type_unqualified(b);
    ka = cc::type_kind(c, a), kb = cc::type_kind(c, b);
    if (cc::type_is_compatible(c, a, b) ||
        (top && (ka == cc::AstTypeVoid || kb == cc::AstTypeVoid)))
        return true;
    if ((cc::type_at(c, a)->flags ^ cc::type_at(c, b)->flags) &
        cc::AstTypeFlagAtomic)
        return false;
    if (ka == cc::AstTypePointer && kb == cc::AstTypePointer)
        return cc::conversion_pointer_target_is_ok_nested(
            c, cc::type_at(c, a)->base, cc::type_at(c, b)->base, false);
    if (top && (cc::type_is_integer(c, a) || ka == cc::AstTypeEnum) &&
        (cc::type_is_integer(c, b) || kb == cc::AstTypeEnum))
        return cc::type_size(c, a) ==
               cc::type_size(
                   c,
                   b); /* -Wpointer-sign (a warning; only the pointee itself) */
    if (ka == cc::AstTypeArray && kb == cc::AstTypeArray)
        return cc::conversion_pointer_target_is_ok_nested(
            c, cc::type_at(c, a)->base, cc::type_at(c, b)->base, false);
    return false;
}

static bool conversion_pointer_target_is_ok(cc::Context *c,
                                            cc::AstQualifiedType a,
                                            cc::AstQualifiedType b)
{
    return cc::conversion_pointer_target_is_ok_nested(c, a, b, true);
}

/* -Wincompatible-pointer-types-discards-qualifiers: the pointee loses const/volatile/restrict */
/* const char ** from char **: the levels below the pointee differ in qualifiers (clang's
   IncompatibleNestedPointerQualifiers: the types otherwise the same) */
static bool conversion_nested_qualifiers_differ(cc::Context *c,
                                                cc::AstQualifiedType a,
                                                cc::AstQualifiedType b)
{
    bool d = false;

    while (cc::type_is_pointer(c, a) && cc::type_is_pointer(c, b)) {
        a = cc::type_at(c, a)->base, b = cc::type_at(c, b)->base;
        d |= (cc::ast_type_qualifiers(a) & cc::AstQualifierMask) !=
             (cc::ast_type_qualifiers(b) & cc::AstQualifierMask);
    }
    return d && cc::type_is_compatible(c, cc::ast_type_unqualified(a),
                                       cc::ast_type_unqualified(b));
}

/* a warning about the implicit conversion of n to to, in clang's words for the context */
static void conv_warn(cc::Context *c, uint32_t n, cc::AstQualifiedType to,
                      const char *flag, const char *const *g, const char *what)
{
    diag::Span r = cc::node_range(c, n);
    const char *f = cc::type_array_name(c, cc::conversion_source_type(c, n)),
               *t = cc::tyname(c, to);
    uint32_t loc = 0;
    if (c->cv_what == cc::CcConversionContextArgument ||
        c->cv_what == cc::CcConversionContextReturn) {
        loc = r.b;
    } else {
        loc = c->cv_loc;
    }
    bool on = false;

    switch (c->cv_what) {
    case cc::CcConversionContextInitializer:
        on = cc::report_warning(
            c, flag, true, g, loc, &r, 1, nullptr, 0,
            "initializing '%s' with an expression of type '%s' %s", t, f, what);
        break;
    case cc::CcConversionContextArgument:
        on = cc::report_warning(c, flag, true, g, loc, &r, 1, nullptr, 0,
                                "passing '%s' to parameter of type '%s' %s", f,
                                t, what);
        break;
    case cc::CcConversionContextReturn:
        on = cc::report_warning(
            c, flag, true, g, loc, &r, 1, nullptr, 0,
            "returning '%s' from a function with result type '%s' %s", f, t,
            what);
        break;
    default:
        on = cc::report_warning(c, flag, true, g, loc, &r, 1, nullptr, 0,
                                "assigning to '%s' from '%s' %s", t, f, what);
    }
    if (on && c->cv_what == cc::CcConversionContextArgument)
        cc::conversion_parameter_note(c);
}

static void conversion_qualifiers_discarded_report(cc::Context *c, uint32_t n,
                                                   cc::AstQualifiedType to,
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
CC_PRIVATE uint32_t conversion_check(cc::Context *c, uint32_t n,
                                     cc::AstQualifiedType to)
{
    cc::AstQualifiedType from = cc::node_at(c, n)->ty;

    if (cc::node_at(c, n)->flags & cc::AstNodeFlagError)
        return n;
    if (cc::type_is_pointer(c, to) &&
        (cc::type_is_integer(c, from) ||
         cc::type_kind(c, from) == cc::AstTypeEnum) &&
        !cc::expression_is_null_pointer_constant(c, n) &&
        cc::type_kind(c, from) != cc::AstTypeBool) {
        cc::conversion_error_report(
            c, n, to, "incompatible integer to pointer conversion",
            "-Wint-conversion", "ext_typecheck_convert_int_pointer");
    } else if ((cc::type_is_integer(c, to) ||
                cc::type_kind(c, to) == cc::AstTypeEnum) &&
               cc::type_kind(c, to) != cc::AstTypeBool &&
               cc::type_is_pointer(c, from)) {
        cc::conversion_error_report(
            c, n, to, "incompatible pointer to integer conversion",
            "-Wint-conversion", "ext_typecheck_convert_pointer_int");
    } else if (cc::type_is_pointer(c, to) && cc::type_is_pointer(c, from) &&
               !(cc::type_at(c, to)->flags & cc::AstTypeFlagBlock) &&
               !(cc::type_at(c, from)->flags & cc::AstTypeFlagBlock) &&
               !cc::conversion_pointer_target_is_ok(
                   c, cc::type_at(c, to)->base, cc::type_at(c, from)->base)) {
        if (cc::type_is_function(c, cc::type_at(c, to)->base) &&
            cc::type_is_function(c, cc::type_at(c, from)->base))
            cc::conversion_error_report(
                c, n, to, "incompatible function pointer types",
                "-Wincompatible-function-pointer-types",
                "ext_typecheck_convert_incompatible_function_pointer");
        else
            cc::conversion_error_report(
                c, n, to, "incompatible pointer types",
                "-Wincompatible-pointer-types",
                "ext_typecheck_convert_incompatible_pointer");
    } else {
        if (cc::type_is_pointer(c, to) && cc::type_is_pointer(c, from) &&
            !cc::type_is_function(c, cc::type_at(c, to)->base) &&
            !cc::type_is_function(c, cc::type_at(c, from)->base) &&
            (cc::ast_type_qualifiers(cc::type_at(c, from)->base) &
             ~cc::ast_type_qualifiers(cc::type_at(c, to)->base) &
             cc::AstQualifierMask))
            cc::conversion_qualifiers_discarded_report(c, n, to, false);
        else if (cc::type_is_pointer(c, to) && cc::type_is_pointer(c, from) &&
                 cc::conversion_nested_qualifiers_differ(
                     c, cc::type_at(c, to)->base, cc::type_at(c, from)->base))
            cc::conversion_qualifiers_discarded_report(c, n, to, true);
        else if (cc::type_is_pointer(c, to) && cc::type_is_pointer(c, from) &&
                 cc::type_is_integer(c, cc::type_at(c, to)->base) &&
                 cc::type_is_integer(c, cc::type_at(c, from)->base) &&
                 !cc::type_is_compatible(
                     c, cc::ast_type_unqualified(cc::type_at(c, to)->base),
                     cc::ast_type_unqualified(cc::type_at(c, from)->base))) {
            static constexpr const char *const g[] = {"pointer-sign", nullptr};

            conv_warn(c, n, to, "pointer-sign", g,
                      "converts between pointers to integer types with "
                      "different sign");
        }
        return n;
    }
    cc::node_at(c, n)->flags |=
        cc::AstNodeFlagError; /* no second message from convert */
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
static void conversion_literal_check(cc::Context *c, uint32_t n,
                                     cc::AstQualifiedType to)
{
    uint32_t e = n, lit = 0;
    double v = NAN, t = 0.0;
    char vs[64], ts[48];
    const char *what = nullptr;

    while (cc::node_at(c, e)->op == cc::AstNodeCast && !c->span[e].e &&
           cc::node_at(c, e)->a)
        e = cc::node_at(c, e)->a;
    lit = cc::node_at(c, e)->op == cc::AstNodeUnary &&
                  cc::node_at(c, e)->aux == lex::LexTokenMinus
              ? cc::node_at(c, e)->a
              : e;
    if (cc::node_at(c, lit)->op != cc::AstNodeFloatNumber ||
        cc::type_is_float128(c, cc::node_at(c, lit)->ty) ||
        cc::type_size(c, cc::node_at(c, lit)->ty) > 8)
        return;
    v = c->fpool[cc::node_at(c, lit)->a];
    if (lit != e)
        v = -v;
    t = trunc(v);
    if (cc::type_kind(c, to) == cc::AstTypeBool) {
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
        int w = static_cast<int>(cc::type_integer_bits(c, to));
        bool sg = cc::type_is_signed(c, to);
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
            {.b = c->cv_what == cc::CcConversionContextArgument ? c->cv_callee
                                                                : c->cv_loc,
             .e = 0},
            {.b = cc::node_at(c, e)->loc,
             .e = pp::token_end_find(c->p, cc::node_at(c, lit)->loc)}};

        r[0].e = pp::token_end_find(c->p, r[0].b);
        if (what) {
            cc::report_warning(
                c, "literal-conversion", true, cc::warning_group_conversion,
                r[1].b, r, 2, nullptr, 0,
                "implicit conversion of out of range value from "
                "'%s' to '%s' is undefined",
                cc::tyname(c, cc::node_at(c, lit)->ty), cc::tyname(c, to));
            return;
        }
        cc::conversion_float_format(
            vs, v, cc::type_size(c, cc::node_at(c, lit)->ty) == 4 ? 8 : 16);
        cc::report_warning(
            c, "literal-conversion", true, cc::warning_group_conversion, r[1].b,
            r, 2, nullptr, 0,
            "implicit conversion from '%s' to '%s' changes value from %s to %s",
            cc::tyname(c, cc::node_at(c, lit)->ty), cc::tyname(c, to), vs, ts);
    }
}

/* -Wconstant-conversion: integer constant n converted to the narrower integer to */

/* n's value depends on a __builtin_(dynamic_)object_size whose object vcc does not
   know (folded to (size_t)-1 or 0, which clang leaves to code generation) */
static bool conversion_object_size_is_unknown(cc::Context *c, uint32_t n,
                                              int depth)
{
    const cc::Node *x = cc::node_at(c, n);
    I128 sz = 0;
    cc::Value mode{};

    if (!n || depth > 32)
        return false;
    switch (x->op) {
    case cc::AstNodeBuiltin:
        if (x->aux != cc::CcBuiltinObjectSize &&
            x->aux != cc::CcBuiltinDynamicObjectSize)
            return false;
        return x->c != 2 || !cc::eval(c, c->lists[x->b + 1], &mode) ||
               mode.kind != cc::CcValueInteger ||
               !cc::builtin_object_size(c, c->lists[x->b],
                                        static_cast<unsigned>(mode.i), &sz);
    case cc::AstNodeCast:
    case cc::AstNodeUnary:
        return cc::conversion_object_size_is_unknown(c, x->a, depth + 1);
    case cc::AstNodeBinary:
        return cc::conversion_object_size_is_unknown(c, x->a, depth + 1) ||
               cc::conversion_object_size_is_unknown(c, x->b, depth + 1);
    case cc::AstNodeConditional:
        return cc::conversion_object_size_is_unknown(c, x->a, depth + 1) ||
               cc::conversion_object_size_is_unknown(c, x->b, depth + 1) ||
               cc::conversion_object_size_is_unknown(c, x->c, depth + 1);
    default:
        return false;
    }
}

CC_PRIVATE void conversion_constant_check(cc::Context *c, uint32_t n,
                                          cc::AstQualifiedType to)
{
    cc::AstQualifiedType from = cc::node_at(c, n)->ty;
    cc::Value cv{};
    int tw = 0, sw = 0, lw = 0;
    bool tnn = false, lnn = false, deferred = false;
    I128 v = 0, t = 0;

    if (cc::node_at(c, n)->op == cc::AstNodeConditional &&
        cc::node_at(c, n)->b &&
        cc::node_at(c, n)
            ->c) { /* clang: each arm (the taken one), in its own type */
        cc::Value cc0{};
        int k0 = 0, k1 = 2;

        if (cc::eval(c, cc::node_at(c, n)->a, &cc0) &&
            cc0.kind == cc::CcValueInteger)
            k0 = cc0.i == 0, k1 = k0 + 1;
        for (int k = k0; k < k1; k++) {
            uint32_t e = 0;
            if (k) {
                e = cc::node_at(c, n)->c;
            } else {
                e = cc::node_at(c, n)->b;
            }

            while (cc::node_at(c, e)->op == cc::AstNodeCast && !c->span[e].e &&
                   cc::node_at(c, e)->a)
                e = cc::node_at(c, e)->a;
            cc::conversion_constant_check(c, e, to);
        }
        return;
    }
    if (cc::node_at(c, n)->op ==
        cc::AstNodeComma) { /* clang: the right operand, at the comma */
        uint32_t sl = c->cv_loc;
        uint8_t sw2 = c->cv_what;

        c->cv_loc = cc::node_at(c, n)->loc,
        c->cv_what = cc::CcConversionContextInitializer;
        cc::conversion_constant_check(c, cc::node_at(c, n)->b, to);
        c->cv_loc = sl, c->cv_what = sw2;
        return;
    }
    if (cc::type_is_integer(c, to) && cc::type_is_float(c, from) &&
        !c->unevaluated) { /* (immediate: also in dead code) */
        cc::conversion_literal_check(c, n, to);
        return;
    }
    if (!cc::type_is_integer(c, to) || !cc::type_is_integer(c, from) ||
        cc::type_kind(c, to) == cc::AstTypeBool ||
        cc::type_kind(c, from) == cc::AstTypeBool || c->unevaluated ||
        !cc::eval(c, n, &cv) || cv.kind != cc::CcValueInteger)
        return;
    tw = static_cast<int>(cc::type_integer_bits(c, to)),
    sw = static_cast<int>(cc::type_integer_bits(c, from));
    if (tw >= sw || tw > 64)
        return;
    /* clang: __builtin_object_size of an unknown object is no constant here (its
	   evaluator leaves it to code generation): no -Wconstant-conversion for the
	   (size_t)-1 or what arithmetic makes of it, nouveau's __member_size(p) /
	   sizeof(*p); a known size warns as any constant */
    if (cc::conversion_object_size_is_unknown(c, n, 0))
        return;
    tnn = !cc::type_is_signed(c, to);
    v = cv.i;
    if (!cc::type_is_signed(c, from) && sw <= 64)
        v = static_cast<I128>(static_cast<uint64_t>(v) &
                              (sw == 64 ? ~0ull : (1ull << sw) - 1));
    lw = cc::conversion_integer_range(v, &lnn);
    if (lw > tw &&
        c->dead) /* clang's DiagRuntimeBehavior: not in unreachable code */
        return;
    if (lw > tw) /* (crange counts a negative range's sign bit) */
        deferred = true;
    else if (lw == tw && !tnn && lnn && cc::type_is_signed(c, from)) {
        /* clang's isSameWidthConstantConversion: not a hex/octal literal, not a char in braces */
        uint32_t e = n;

        while (cc::node_at(c, e)->op == cc::AstNodeCast && !c->span[e].e &&
               cc::node_at(c, e)->a)
            e = cc::node_at(c, e)->a;
        uint32_t b = cc::node_range(c, e).b;
        int ch = 0;

        while ((ch = pp::location_char(c->p, b)) == '(' || ch == ' ' ||
               ch == '\t')
            b++;
        if ((cc::node_at(c, e)->op == cc::AstNodeNumber
                 ? (cc::node_at(c, e)->aux & cc::AstNumberRadix)
                 : ch == '0') ||
            ((cc::type_kind(c, to) == cc::AstTypeChar ||
              cc::type_kind(c, to) == cc::AstTypeSignedChar) &&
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
        if (c->cv_what == cc::CcConversionContextArgument) {
            cl = c->cv_callee;
        } else {
            cl = c->cv_loc;
        }
        diag::Span r[2] = {{.b = cl, .e = pp::token_end_find(c->p, cl)},
                           cc::node_range_bare(c, n)};
        uint32_t at = r[1].b;
        char msg[112];

        while (pp::location_char(c->p, at) == '(' ||
               pp::location_char(c->p, at) == ' ') /* clang: (v) at v */
            at++;

        snprintf(msg, sizeof msg,
                 "implicit conversion from '%s' to '%s' changes value from "
                 "%lld to %lld",
                 cc::tyname(c, from), cc::tyname(c, to),
                 static_cast<long long>(v), static_cast<long long>(t));
        std::array<char, 48> vs;

        snprintf(vs.data(), sizeof vs, "%lld",
                 static_cast<long long>(
                     v)); /* (clang: "expanded from macro" at the constant) */
        if (deferred && c->fn && !c->defer_rt) {
            diag::next_id = "warn_impcast_integer_precision_constant";
            cc::report_runtime_defer(
                c, "constant-conversion", cc::warning_group_conversion, at, r,
                2, vs.data(), static_cast<uint32_t>(strlen(vs.data())), "%s",
                msg);
            diag::next_id = nullptr;
            return;
        }
        {
            diag::Record *d = nullptr;

            diag::next_id = "warn_impcast_integer_precision_constant";
            d = cc::report_warning_begin(c, "constant-conversion", true,
                                         cc::warning_group_conversion, at, "%s",
                                         msg);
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
CC_PRIVATE void conversion_bitfield_constant_check(cc::Context *c,
                                                   const cc::Field *f,
                                                   uint32_t v, uint32_t op)
{
    static constexpr const char *const g[] = {"bitfield-constant-conversion",
                                              "constant-conversion",
                                              "conversion", nullptr};
    cc::Value cv{};
    int w = f->width;
    bool sg = cc::type_is_signed(c, f->ty);
    I128 x = 0, t = 0;

    if (cc::type_kind(c, f->ty) == cc::AstTypeBool ||
        !cc::type_is_integer(c, cc::node_at(c, v)->ty) ||
        cc::type_kind(c, cc::node_at(c, v)->ty) == cc::AstTypeBool || w <= 0 ||
        w > 64 || c->unevaluated || !cc::eval(c, v, &cv) ||
        cv.kind != cc::CcValueInteger)
        return;
    x = cv.i;
    if (!cc::type_is_signed(c, cc::node_at(c, v)->ty) &&
        cc::type_size(c, cc::node_at(c, v)->ty) <= 8)
        x = static_cast<I128>(
            static_cast<uint64_t>(x) &
            (cc::type_size(c, cc::node_at(c, v)->ty) == 8
                 ? ~0ull
                 : (1ull << cc::type_size(c, cc::node_at(c, v)->ty) * 8) - 1));
    t = static_cast<I128>(static_cast<uint64_t>(x) &
                          (w == 64 ? ~0ull : (1ull << w) - 1));
    if (sg && (t >> (w - 1)) & 1)
        t -= static_cast<I128>(1) << w;
    if (t == x || (!sg && x < 0 && x >= -(static_cast<I128>(1) << (w - 1))))
        return;
    {
        diag::Span r[1] = {cc::node_range(c, v)};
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
            cc::tyname(c, cc::node_at(c, v)->ty),
            one ? "a one-bit wide bit-field" : "bit-field",
            static_cast<long long>(x), static_cast<long long>(t));
    }
}

/* clang spells the array type of this warning without the space: 'int[4]' */
CC_PRIVATE const char *type_array_name(cc::Context *c, cc::AstQualifiedType t)
{
    const char *s = cc::tyname(c, t), *sp = strstr(s, " [");
    char *o = nullptr;

    if (!sp)
        return s;
    o = static_cast<char *>(cc::heap_allocate(c, strlen(s) + 1));
    memcpy(o, s, static_cast<size_t>(sp - s));
    strcpy(o + (sp - s), sp + 1);
    return o;
}

/* clang's DiagRuntimeBehavior: nothing in unevaluated operands and constant expressions, and in a
   function nothing in code its CFG finds unreachable (at file scope a dead ?: branch still warns) */
CC_PRIVATE bool report_runtime_is_quiet(const cc::Context *c)
{
    return c->unevaluated || c->cexpr || (c->dead && c->fn);
}

CC_PRIVATE void format_i128(char *b, size_t n, I128 v)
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
CC_PRIVATE const char *conversion_char_signedness(cc::Context *c,
                                                  cc::AstQualifiedType t)
{
    if (cc::type_kind(c, t) != cc::AstTypeChar)
        return "";
    if (c->o->target == pp::PpDarwin) {
        return " (plain 'char' is signed on Apple and "
               "x86, unsigned on Arm and RISC-V Linux)";
    }
    return " (plain 'char' is unsigned on Arm and "
           "RISC-V Linux, signed on Apple and x86)";
}

} // namespace cc
