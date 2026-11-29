/* vcc front end: floating-point builtin call construction. */
#include "cc-internal.h"

/* __builtin_fpclassify(nan, infinite, normal, subnormal, zero, x)'s
   tree of conditionals on its arguments v[0..6) (also the C++ front end's,
   through ast_builder_builtin_call) */
CC_PRIVATE uint32_t cc_fpclassify_build(cc *c, const uint32_t *v, uint32_t loc)
{
    uint32_t saved[6], pre[6];

    for (int i = 0; i < 6; i++) {
        uint32_t a = cc_node_rvalue(c, v[i]);
        if (i < 5)
            a = cc_conversion_apply(c, a, cc_type_basic(AST_TYPE_INT));
        saved[i] = cc_lowering_once(c, a, &pre[i]);
    }
    /* Match clang's classification tree: save the operand once, test zero,
     * then NaN and infinity, and finally distinguish normal/subnormal.
     * A class code is evaluated as its corresponding test is reached. */
    cc_id_list unary;
    cc_id_list_init(&unary);
    cc_id_list_append(c, &unary, cc_node_rvalue(c, saved[5]));
    uint32_t n = cc_conditional_build(
        c,
        cc_builtin_node_new(c, CC_BUILTIN_ISNORMAL, cc_type_basic(AST_TYPE_INT),
                            loc, &unary),
        saved[2], saved[3], loc);
    n = cc_lowering_sequence(c, pre[2], cc_lowering_sequence(c, pre[3], n));
    const int ids[] = {CC_BUILTIN_ISNAN, CC_BUILTIN_ISINF};
    for (int i = 1; i >= 0; i--)
        n = cc_lowering_sequence(
            c, pre[i],
            cc_conditional_build(
                c,
                cc_builtin_node_new(c, ids[i], cc_type_basic(AST_TYPE_INT), loc,
                                    &unary),
                saved[i], n, loc));
    n = cc_lowering_sequence(
        c, pre[4], cc_conditional_build(c, saved[5], n, saved[4], loc));
    return cc_lowering_sequence(c, pre[5], n);
}

CC_PRIVATE uint32_t cc_builtin_math_call_build(cc *c, const cc_builtin *b,
                                               uint32_t loc, bool *handled)
{
    cc_id_list args;
    *handled = false;
    switch (b->id) {
    case CC_BUILTIN_ISFPCLASS: {
        *handled = true;
        i128 mask;
        unsigned nargs = 2;
        uint32_t pre;

        cc_builtin_arguments_parse(c, &args);
        if (args.n != nargs) {
            cc_builtin_arity_check(c, loc, nargs, &args);
            return cc_node_error_new(c, loc);
        }
        if (!cc_type_is_float(c, AST_NODE(args.v[0])->ty)) {
            cc_report_error(c, AST_NODE(args.v[0])->loc,
                            "floating point classification requires argument "
                            "of floating point type (passed in '%s')",
                            tyname(c, AST_NODE(args.v[0])->ty));
            return cc_node_error_new(c, loc);
        }
        if (!cc_constant_integer(c, args.v[1], &mask)) {
            cc_report_error(
                c, loc, "argument to '%s' must be a constant integer", b->name);
            return cc_node_error_new(c, loc);
        }
        if (mask < 0 || mask > 1023) {
            cc_report_error(
                c, loc,
                "argument value %lld is outside the valid range [0, 1023]",
                (long long)mask);
            return cc_node_error_new(c, loc);
        }
        uint32_t a = cc_lowering_once(c, cc_node_rvalue(c, args.v[0]), &pre);
        cc_id_list unary;
        cc_id_list_init(&unary);
        cc_id_list_append(c, &unary, cc_node_rvalue(c, a));
        uint32_t sign = cc_builtin_node_new(
            c, CC_BUILTIN_SIGNBIT, cc_type_basic(AST_TYPE_INT), loc, &unary);
        /* Each pair is the negative/positive membership bit, except NaNs,
		 * whose class is determined by the quiet bit rather than their sign. */
        const int bits[5][2] = {{0, 1}, {2, 9}, {3, 8}, {4, 7}, {5, 6}};
        uint32_t member[5];
        for (int i = 0; i < 5; i++) {
            uint32_t neg =
                cc_node_integer_new(c, !!(mask & ((i128)1 << bits[i][0])),
                                    cc_type_basic(AST_TYPE_INT), loc);
            uint32_t pos =
                cc_node_integer_new(c, !!(mask & ((i128)1 << bits[i][1])),
                                    cc_type_basic(AST_TYPE_INT), loc);
            uint32_t cond = i ? sign
                              : cc_builtin_node_new(c, CC_BUILTIN_ISSIGNALING,
                                                    cc_type_basic(AST_TYPE_INT),
                                                    loc, &unary);
            member[i] = cc_conditional_build(c, cond, neg, pos, loc);
        }
        uint32_t n = cc_conditional_build(c, a, member[3], member[4], loc);
        const int ids[] = {CC_BUILTIN_ISNAN, CC_BUILTIN_ISINF,
                           CC_BUILTIN_ISNORMAL};
        for (int i = 2; i >= 0; i--)
            n = cc_conditional_build(
                c,
                cc_builtin_node_new(c, ids[i], cc_type_basic(AST_TYPE_INT), loc,
                                    &unary),
                member[i], n, loc);
        return cc_lowering_sequence(c, pre, n);
    }
    case CC_BUILTIN_FPCLASSIFY: {
        *handled = true;
        cc_builtin_arguments_parse(c, &args);
        if (args.n != 6) {
            cc_builtin_arity_check(c, loc, 6, &args);
            return cc_node_error_new(c, loc);
        }
        if (!cc_type_is_float(c, AST_NODE(args.v[5])->ty)) {
            cc_report_error(c, AST_NODE(args.v[5])->loc,
                            "floating point classification requires argument "
                            "of floating point type (passed in '%s')",
                            tyname(c, AST_NODE(args.v[5])->ty));
            return cc_node_error_new(c, loc);
        }
        return cc_fpclassify_build(c, args.v, loc);
    }
    default:
        return 0;
    }
}

/* abs, labs and llabs (name[0..length)) of an argument of their own type,
   computed here, as clang: x < 0 ? 0 - x : x; 0 for any other call */
CC_PRIVATE uint32_t cc_builtin_abs_build(cc *c, const char *name, size_t length,
                                         uint32_t arg, uint32_t loc)
{
    static const struct abs_function {
        const char *name;
        int kind;
    } functions[] = {{"abs", AST_TYPE_INT},
                     {"labs", AST_TYPE_LONG},
                     {"llabs", AST_TYPE_LONG_LONG}};

    for (size_t fi = 0; fi < sizeof functions / sizeof functions[0]; fi++) {
        const struct abs_function *f = &functions[fi];
        if (strlen(f->name) != length || memcmp(f->name, name, length) ||
            AST_TYPE_KIND(c, AST_NODE(arg)->ty) != f->kind)
            continue;
        ast_qualified_type t = cc_type_basic(f->kind);
        uint32_t pre, x = cc_lowering_once(c, arg, &pre);
        uint32_t neg = cc_node_binary_new(
            c, LEX_TOKEN_MINUS, t, cc_node_integer_new(c, 0, t, loc), x, loc);
        uint32_t lt =
            cc_node_binary_new(c, LEX_TOKEN_LESS, cc_type_basic(AST_TYPE_INT),
                               x, cc_node_integer_new(c, 0, t, loc), loc);

        return cc_lowering_sequence(c, pre,
                                    cc_conditional_build(c, lt, neg, x, loc));
    }
    return 0;
}

/* [sqrt, fmin, fmax] of float or double computed here, as clang does when
   optimizing: call is the library call already built, name the function it
   calls.  sqrt keeps it for a negative argument, which sets errno; 0 if the
   call is not one of these */
CC_PRIVATE uint32_t cc_builtin_math_inline_build(cc *c, const char *name,
                                                 size_t length, uint32_t call,
                                                 uint32_t loc)
{
    if (!c->o->opt || c->o->general_regs_only ||
        (!CC_X86_64(c) && c->o->target != PP_LINUX_AARCH64) ||
        AST_NODE(call)->op != AST_NODE_CALL)
        return 0;
    bool single = length && name[length - 1] == 'f';
    size_t stem = length - (size_t)single;
    bool root = stem == 4 && !memcmp(name, "sqrt", 4);
    bool low = stem == 4 && !memcmp(name, "fmin", 4);
    bool high = stem == 4 && !memcmp(name, "fmax", 4);
    uint32_t count = 2;

    if (root)
        count = 1;
    if ((!root && !low && !high) || AST_NODE(call)->c != count)
        return 0;
    int kind = AST_TYPE_DOUBLE;

    if (single)
        kind = AST_TYPE_FLOAT;
    ast_qualified_type t = cc_type_basic(kind),
                       truth = cc_type_basic(AST_TYPE_INT);
    uint32_t first = AST_NODE(call)->b, arg[2] = {0, 0};

    if (AST_TYPE_KIND(c, AST_NODE(call)->ty) != kind)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        arg[i] = c->lists[first + i];
        if (AST_TYPE_KIND(c, AST_NODE(arg[i])->ty) != kind)
            return 0;
    }
    cc_value constant;

    if (root) {
        /* (a constant argument stays a call, which constant evaluation
           folds) */
        if (cc_eval(c, arg[0], &constant))
            return 0;
        uint32_t pre, x = cc_lowering_once(c, arg[0], &pre);
        cc_id_list one;

        cc_id_list_init(&one);
        cc_id_list_append(c, &one, x);
        uint32_t result =
            cc_builtin_node_new(c, CC_BUILTIN_FAST_SQRT, t, loc, &one);

        if (!c->o->no_math_errno) {
            c->lists[first] = x;
            uint32_t negative =
                cc_node_binary_new(c, LEX_TOKEN_LESS, truth, x,
                                   cc_node_float_new(c, 0.0, t, loc), loc);

            result = cc_conditional_build(c, negative, call, result, loc);
        }
        return cc_lowering_sequence(c, pre, result);
    }
    /* a NaN argument gives the other one:
       x != x ? y : y < x ? y : x (fmax: y > x) */
    uint32_t pre_x, pre_y, x = cc_lowering_once(c, arg[0], &pre_x),
                           y = cc_lowering_once(c, arg[1], &pre_y);
    int better = LEX_TOKEN_LESS;

    if (high)
        better = LEX_TOKEN_GREATER;
    uint32_t pick = cc_conditional_build(
        c, cc_node_binary_new(c, better, truth, y, x, loc), y, x, loc);
    uint32_t result = cc_conditional_build(
        c, cc_node_binary_new(c, LEX_TOKEN_EXCLAMATION_EQUAL, truth, x, x, loc),
        y, pick, loc);

    return cc_lowering_sequence(c, pre_x,
                                cc_lowering_sequence(c, pre_y, result));
}
