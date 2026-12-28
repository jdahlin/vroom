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
            a = cc::conversion_apply(c, a, cc::type_basic(cc::AstTypeInt));
        saved[static_cast<size_t>(i)] = cc::lowering_once(c, a, &pre[i]);
    }
    /* Match clang's classification tree: save the operand once, test zero,
     * then NaN and infinity, and finally distinguish normal/subnormal.
     * A class code is evaluated as its corresponding test is reached. */
    cc::IdList unary;
    cc::id_list_init(c, &unary);
    cc::id_list_append(&unary, cc::node_rvalue(c, saved[5]));
    uint32_t n = cc::conditional_build(
        c,
        cc::builtin_node_new(c, cc::CcBuiltinIsnormal,
                             cc::type_basic(cc::AstTypeInt), loc, &unary),
        saved[2], saved[3], loc);
    n = cc::lowering_sequence(c, pre[2], cc::lowering_sequence(c, pre[3], n));
    const auto ids =
        std::to_array<const int>({cc::CcBuiltinIsnan, cc::CcBuiltinIsinf});
    for (int i = 1; i >= 0; i--)
        n = cc::lowering_sequence(
            c, pre[static_cast<size_t>(i)],
            cc::conditional_build(
                c,
                cc::builtin_node_new(c, ids[static_cast<size_t>(i)],
                                     cc::type_basic(cc::AstTypeInt), loc,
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
    I128 mask = 0;
    uint32_t pre = 0;
    cc::IdList args;
    cc::id_list_init(c, &args);
    cc::id_list_append(&args, argv[0]);
    cc::id_list_append(&args, argv[1]);
    if (!cc::type_is_float(c, cc::node_at(c, args[0])->ty)) {
        cc::report_error(c, cc::node_at(c, args[0])->loc,
                         "floating point classification requires argument "
                         "of floating point type (passed in '%s')",
                         cc::tyname(c, cc::node_at(c, args[0])->ty));
        return cc::node_error_new(c, loc);
    }
    if (!cc::constant_integer(c, args[1], &mask)) {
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
    uint32_t a = cc::lowering_once(c, cc::node_rvalue(c, args[0]), &pre);
    cc::IdList unary;
    cc::id_list_init(c, &unary);
    cc::id_list_append(&unary, cc::node_rvalue(c, a));
    uint32_t sign = cc::builtin_node_new(
        c, cc::CcBuiltinSignbit, cc::type_basic(cc::AstTypeInt), loc, &unary);
    /* Each pair is the negative/positive membership bit, except NaNs,
		 * whose class is determined by the quiet bit rather than their sign. */
    const int bits[5][2] = {{0, 1}, {2, 9}, {3, 8}, {4, 7}, {5, 6}};
    std::array<uint32_t, 5> member;
    for (int i = 0; i < 5; i++) {
        uint32_t neg = cc::node_integer_new(
            c, !!(mask & (static_cast<I128>(1) << bits[i][0])),
            cc::type_basic(cc::AstTypeInt), loc);
        uint32_t pos = cc::node_integer_new(
            c, !!(mask & (static_cast<I128>(1) << bits[i][1])),
            cc::type_basic(cc::AstTypeInt), loc);
        uint32_t cond = 0;
        if (i) {
            cond = sign;
        } else {
            cond = cc::builtin_node_new(c, cc::CcBuiltinIssignaling,
                                        cc::type_basic(cc::AstTypeInt), loc,
                                        &unary);
        }
        member[static_cast<size_t>(i)] =
            cc::conditional_build(c, cond, neg, pos, loc);
    }
    uint32_t n = cc::conditional_build(c, a, member[3], member[4], loc);
    const auto ids = std::to_array<const int>(
        {cc::CcBuiltinIsnan, cc::CcBuiltinIsinf, cc::CcBuiltinIsnormal});
    for (int i = 2; i >= 0; i--)
        n = cc::conditional_build(
            c,
            cc::builtin_node_new(c, ids[static_cast<size_t>(i)],
                                 cc::type_basic(cc::AstTypeInt), loc, &unary),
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
    case cc::CcBuiltinIsfpclass: {
        *handled = true;
        unsigned nargs = 2;

        cc::builtin_arguments_parse(c, &args);
        if (args.size() != nargs) {
            cc::builtin_arity_check(c, loc, nargs, &args);
            return cc::node_error_new(c, loc);
        }
        return cc::builtin_isfpclass_build(c, b, args.data(), loc);
    }
    case cc::CcBuiltinFpclassify: {
        *handled = true;
        cc::builtin_arguments_parse(c, &args);
        if (args.size() != 6) {
            cc::builtin_arity_check(c, loc, 6, &args);
            return cc::node_error_new(c, loc);
        }
        if (!cc::type_is_float(c, cc::node_at(c, args[5])->ty)) {
            cc::report_error(c, cc::node_at(c, args[5])->loc,
                             "floating point classification requires argument "
                             "of floating point type (passed in '%s')",
                             cc::tyname(c, cc::node_at(c, args[5])->ty));
            return cc::node_error_new(c, loc);
        }
        return cc::fpclassify_build(c, args.data(), loc);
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
    } functions[] = {{.name = "abs", .kind = cc::AstTypeInt},
                     {.name = "labs", .kind = cc::AstTypeLong},
                     {.name = "llabs", .kind = cc::AstTypeLongLong}};

    for (const auto &f : functions) {
        if (strlen(f.name) != length || memcmp(f.name, name, length) ||
            cc::type_kind(c, cc::node_at(c, arg)->ty) != f.kind)
            continue;
        cc::AstQualifiedType t = cc::type_basic(f.kind);
        uint32_t pre = 0, x = cc::lowering_once(c, arg, &pre);
        uint32_t neg =
            cc::node_binary_new(c, lex::LexTokenMinus, t,
                                cc::node_integer_new(c, 0, t, loc), x, loc);
        uint32_t lt = cc::node_binary_new(
            c, lex::LexTokenLess, cc::type_basic(cc::AstTypeInt), x,
            cc::node_integer_new(c, 0, t, loc), loc);

        return cc::lowering_sequence(c, pre,
                                     cc::conditional_build(c, lt, neg, x, loc));
    }
    return 0;
}

} // namespace cc
