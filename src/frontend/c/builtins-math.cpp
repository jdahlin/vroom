/* vcc front end: floating-point builtin call construction. */
#include <array>
#include "cc-internal.h"

namespace cc
{

/* __builtin_fpclassify(nan, infinite, normal, subnormal, zero, x)'s
   tree of conditionals on its arguments v[0..6) (also the C++ front end's,
   through ast_builder_builtin_call) */
CC_PRIVATE uint32_t fpclassify_build(cc::Context *c, const uint32_t *v,
                                     uint32_t loc)
{
    uint32_t saved[6], pre[6];

    for (int i = 0; i < 6; i++) {
        uint32_t a = cc::node_rvalue(c, v[i]);
        if (i < 5)
            a = cc::conversion_apply(c, a, cc::type_basic(cc::AST_TYPE_INT));
        saved[static_cast<size_t>(i)] = cc::lowering_once(c, a, &pre[i]);
    }
    /* Match clang's classification tree: save the operand once, test zero,
     * then NaN and infinity, and finally distinguish normal/subnormal.
     * A class code is evaluated as its corresponding test is reached. */
    cc::IdList unary;
    cc::id_list_init(&unary);
    cc::id_list_append(c, &unary, cc::node_rvalue(c, saved[5]));
    uint32_t n = cc::conditional_build(
        c,
        cc::builtin_node_new(c, cc::CC_BUILTIN_ISNORMAL,
                             cc::type_basic(cc::AST_TYPE_INT), loc, &unary),
        saved[2], saved[3], loc);
    n = cc::lowering_sequence(c, pre[2], cc::lowering_sequence(c, pre[3], n));
    const auto ids =
        std::to_array<const int>({cc::CC_BUILTIN_ISNAN, cc::CC_BUILTIN_ISINF});
    for (int i = 1; i >= 0; i--)
        n = cc::lowering_sequence(
            c, pre[static_cast<size_t>(i)],
            cc::conditional_build(
                c,
                cc::builtin_node_new(c, ids[static_cast<size_t>(i)],
                                     cc::type_basic(cc::AST_TYPE_INT), loc,
                                     &unary),
                saved[static_cast<size_t>(i)], n, loc));
    n = cc::lowering_sequence(
        c, pre[4], cc::conditional_build(c, saved[5], n, saved[4], loc));
    return cc::lowering_sequence(c, pre[5], n);
}

/* __builtin_isfpclass(x, mask) of its two arguments (the C++ front end's
   calls too, ast-builder.cpp) */
CC_PRIVATE uint32_t builtin_isfpclass_build(cc::Context *c,
                                            const cc::Builtin *b,
                                            const uint32_t *argv, uint32_t loc)
{
    i128 mask;
    uint32_t pre;
    cc::IdList args;
    cc::id_list_init(&args);
    cc::id_list_append(c, &args, argv[0]);
    cc::id_list_append(c, &args, argv[1]);
    if (!cc::type_is_float(c, AST_NODE(args.v[0])->ty)) {
        cc::report_error(c, AST_NODE(args.v[0])->loc,
                         "floating point classification requires argument "
                         "of floating point type (passed in '%s')",
                         cc::tyname(c, AST_NODE(args.v[0])->ty));
        return cc::node_error_new(c, loc);
    }
    if (!cc::constant_integer(c, args.v[1], &mask)) {
        cc::report_error(c, loc, "argument to '%s' must be a constant integer",
                         b->name);
        return cc::node_error_new(c, loc);
    }
    if (mask < 0 || mask > 1023) {
        cc::report_error(
            c, loc, "argument value %lld is outside the valid range [0, 1023]",
            static_cast<long long>(mask));
        return cc::node_error_new(c, loc);
    }
    uint32_t a = cc::lowering_once(c, cc::node_rvalue(c, args.v[0]), &pre);
    cc::IdList unary;
    cc::id_list_init(&unary);
    cc::id_list_append(c, &unary, cc::node_rvalue(c, a));
    uint32_t sign =
        cc::builtin_node_new(c, cc::CC_BUILTIN_SIGNBIT,
                             cc::type_basic(cc::AST_TYPE_INT), loc, &unary);
    /* Each pair is the negative/positive membership bit, except NaNs,
		 * whose class is determined by the quiet bit rather than their sign. */
    const int bits[5][2] = {{0, 1}, {2, 9}, {3, 8}, {4, 7}, {5, 6}};
    std::array<uint32_t, 5> member;
    for (int i = 0; i < 5; i++) {
        uint32_t neg = cc::node_integer_new(
            c, !!(mask & (static_cast<i128>(1) << bits[i][0])),
            cc::type_basic(cc::AST_TYPE_INT), loc);
        uint32_t pos = cc::node_integer_new(
            c, !!(mask & (static_cast<i128>(1) << bits[i][1])),
            cc::type_basic(cc::AST_TYPE_INT), loc);
        uint32_t cond;
        if (i) {
            cond = sign;
        } else {
            cond = cc::builtin_node_new(c, cc::CC_BUILTIN_ISSIGNALING,
                                        cc::type_basic(cc::AST_TYPE_INT), loc,
                                        &unary);
        }
        member[static_cast<size_t>(i)] =
            cc::conditional_build(c, cond, neg, pos, loc);
    }
    uint32_t n = cc::conditional_build(c, a, member[3], member[4], loc);
    const auto ids = std::to_array<const int>(
        {cc::CC_BUILTIN_ISNAN, cc::CC_BUILTIN_ISINF, cc::CC_BUILTIN_ISNORMAL});
    for (int i = 2; i >= 0; i--)
        n = cc::conditional_build(
            c,
            cc::builtin_node_new(c, ids[static_cast<size_t>(i)],
                                 cc::type_basic(cc::AST_TYPE_INT), loc, &unary),
            member[static_cast<size_t>(i)], n, loc);
    return cc::lowering_sequence(c, pre, n);
}

CC_PRIVATE uint32_t builtin_math_call_build(cc::Context *c,
                                            const cc::Builtin *b, uint32_t loc,
                                            bool *handled)
{
    cc::IdList args;
    *handled = false;
    switch (b->id) {
    case cc::CC_BUILTIN_ISFPCLASS: {
        *handled = true;
        unsigned nargs = 2;

        cc::builtin_arguments_parse(c, &args);
        if (args.n != nargs) {
            cc::builtin_arity_check(c, loc, nargs, &args);
            return cc::node_error_new(c, loc);
        }
        return cc::builtin_isfpclass_build(c, b, args.v, loc);
    }
    case cc::CC_BUILTIN_FPCLASSIFY: {
        *handled = true;
        cc::builtin_arguments_parse(c, &args);
        if (args.n != 6) {
            cc::builtin_arity_check(c, loc, 6, &args);
            return cc::node_error_new(c, loc);
        }
        if (!cc::type_is_float(c, AST_NODE(args.v[5])->ty)) {
            cc::report_error(c, AST_NODE(args.v[5])->loc,
                             "floating point classification requires argument "
                             "of floating point type (passed in '%s')",
                             cc::tyname(c, AST_NODE(args.v[5])->ty));
            return cc::node_error_new(c, loc);
        }
        return cc::fpclassify_build(c, args.v, loc);
    }
    default:
        return 0;
    }
}

/* abs, labs and llabs (name[0..length)) of an argument of their own type,
   computed here, as clang: x < 0 ? 0 - x : x; 0 for any other call */
CC_PRIVATE uint32_t builtin_abs_build(cc::Context *c, const char *name,
                                      size_t length, uint32_t arg, uint32_t loc)
{
    static const struct {
        const char *name;
        int kind;
    } functions[] = {{.name = "abs", .kind = cc::AST_TYPE_INT},
                     {.name = "labs", .kind = cc::AST_TYPE_LONG},
                     {.name = "llabs", .kind = cc::AST_TYPE_LONG_LONG}};

    for (const auto &f : functions) {
        if (strlen(f.name) != length || memcmp(f.name, name, length) ||
            AST_TYPE_KIND(c, AST_NODE(arg)->ty) != f.kind)
            continue;
        cc::ast_qualified_type t = cc::type_basic(f.kind);
        uint32_t pre, x = cc::lowering_once(c, arg, &pre);
        uint32_t neg =
            cc::node_binary_new(c, lex::LEX_TOKEN_MINUS, t,
                                cc::node_integer_new(c, 0, t, loc), x, loc);
        uint32_t lt = cc::node_binary_new(
            c, lex::LEX_TOKEN_LESS, cc::type_basic(cc::AST_TYPE_INT), x,
            cc::node_integer_new(c, 0, t, loc), loc);

        return cc::lowering_sequence(c, pre,
                                     cc::conditional_build(c, lt, neg, x, loc));
    }
    return 0;
}

/* [sqrt, fmin, fmax] of float or double computed here, as clang does when
   optimizing: call is the library call already built, name the function it
   calls.  sqrt keeps it for a negative argument, which sets errno; 0 if the
   call is not one of these */
CC_PRIVATE uint32_t builtin_math_inline_build(cc::Context *c, const char *name,
                                              size_t length, uint32_t call,
                                              uint32_t loc)
{
    if (!c->o->opt || c->o->general_regs_only ||
        (!CC_X86_64(c) && c->o->target != pp::PP_LINUX_AARCH64) ||
        AST_NODE(call)->op != cc::AST_NODE_CALL)
        return 0;
    bool single = length && name[length - 1] == 'f';
    size_t stem = length - static_cast<size_t>(single);
    bool root = stem == 4 && !memcmp(name, "sqrt", 4);
    bool low = stem == 4 && !memcmp(name, "fmin", 4);
    bool high = stem == 4 && !memcmp(name, "fmax", 4);
    uint32_t count = 2;

    if (root)
        count = 1;
    if ((!root && !low && !high) || AST_NODE(call)->c != count)
        return 0;
    int kind = cc::AST_TYPE_DOUBLE;

    if (single)
        kind = cc::AST_TYPE_FLOAT;
    cc::ast_qualified_type t = cc::type_basic(kind),
                           truth = cc::type_basic(cc::AST_TYPE_INT);
    uint32_t first = AST_NODE(call)->b;
    std::array<uint32_t, 2> arg = {0, 0};

    if (AST_TYPE_KIND(c, AST_NODE(call)->ty) != kind)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        arg[i] = c->lists[first + i];
        if (AST_TYPE_KIND(c, AST_NODE(arg[i])->ty) != kind)
            return 0;
    }
    cc::Value constant;

    if (root) {
        /* (a constant argument stays a call, which constant evaluation
           folds) */
        if (cc::eval(c, arg[0], &constant))
            return 0;
        uint32_t pre, x = cc::lowering_once(c, arg[0], &pre);
        cc::IdList one;

        cc::id_list_init(&one);
        cc::id_list_append(c, &one, x);
        uint32_t result =
            cc::builtin_node_new(c, cc::CC_BUILTIN_FAST_SQRT, t, loc, &one);

        if (!c->o->no_math_errno) {
            c->lists[first] = x;
            uint32_t negative =
                cc::node_binary_new(c, lex::LEX_TOKEN_LESS, truth, x,
                                    cc::node_float_new(c, 0.0, t, loc), loc);

            result = cc::conditional_build(c, negative, call, result, loc);
        }
        return cc::lowering_sequence(c, pre, result);
    }
    /* a NaN argument gives the other one:
       x != x ? y : y < x ? y : x (fmax: y > x) */
    uint32_t pre_x, pre_y, x = cc::lowering_once(c, arg[0], &pre_x),
                           y = cc::lowering_once(c, arg[1], &pre_y);
    int better = lex::LEX_TOKEN_LESS;

    if (high)
        better = lex::LEX_TOKEN_GREATER;
    uint32_t pick = cc::conditional_build(
        c, cc::node_binary_new(c, better, truth, y, x, loc), y, x, loc);
    uint32_t result = cc::conditional_build(
        c,
        cc::node_binary_new(c, lex::LEX_TOKEN_EXCLAMATION_EQUAL, truth, x, x,
                            loc),
        y, pick, loc);

    return cc::lowering_sequence(c, pre_x,
                                 cc::lowering_sequence(c, pre_y, result));
}

} // namespace cc
