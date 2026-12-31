/* vcc front end: floating-point builtin call construction. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* __builtin_fpclassify(nan, infinite, normal, subnormal, zero, x)'s
   tree of conditionals on its arguments v[0..6) (also the C++ front end's,
   through ast_builder_builtin_call) */
uint32_t fpclassify_build(Context *c, const uint32_t *v, uint32_t loc)
{
    std::array<uint32_t, 6> saved;
    std::array<uint32_t, 6> pre;

    for (uint32_t i = 0; i < 6; i++) {
        uint32_t a = node_rvalue(c, v[i]);
        if (i < 5)
            a = conversion_apply(c, a, type_basic(AstTypeKind::Int));
        saved[static_cast<size_t>(i)] = lowering_once(c, a, &pre[i]);
    }
    /* Match clang's classification tree: save the operand once, test zero,
     * then NaN and infinity, and finally distinguish normal/subnormal.
     * A class code is evaluated as its corresponding test is reached. */
    IdList unary;
    id_list_init(c, &unary);
    id_list_append(&unary, node_rvalue(c, saved[5]));
    uint32_t n = conditional_build(
        c,
        builtin_node_new(c, BuiltinId::Isnormal, type_basic(AstTypeKind::Int),
                         loc, &unary),
        saved[2], saved[3], loc);
    n = lowering_sequence(c, pre[2], lowering_sequence(c, pre[3], n));
    const auto ids =
        std::to_array<const BuiltinId>({BuiltinId::Isnan, BuiltinId::Isinf});
    for (int i = 1; i >= 0; i--)
        n = lowering_sequence(
            c, pre[static_cast<size_t>(i)],
            conditional_build(c,
                              builtin_node_new(c, ids[static_cast<size_t>(i)],
                                               type_basic(AstTypeKind::Int),
                                               loc, &unary),
                              saved[static_cast<size_t>(i)], n, loc));
    n = lowering_sequence(c, pre[4],
                          conditional_build(c, saved[5], n, saved[4], loc));
    return lowering_sequence(c, pre[5], n);
}

/* __builtin_isfpclass(x, mask) of its two arguments (the C++ front end's
   calls too, ast-builder.cpp) */
uint32_t builtin_isfpclass_build(Context *c, const Builtin *b,
                                 const uint32_t *argv, uint32_t loc)
{
    I128 mask = 0;
    uint32_t pre = 0;
    IdList args;
    id_list_init(c, &args);
    id_list_append(&args, argv[0]);
    id_list_append(&args, argv[1]);
    if (!type_is_float(c, node_at(c, args[0])->ty)) {
        report_error(c, node_at(c, args[0])->loc,
                     "floating point classification requires argument "
                     "of floating point type (passed in '%s')",
                     tyname(c, node_at(c, args[0])->ty));
        return node_error_new(c, loc);
    }
    if (!constant_integer(c, args[1], &mask)) {
        report_error(c, loc, "argument to '%s' must be a constant integer",
                     b->name);
        return node_error_new(c, loc);
    }
    if (mask < 0 || mask > 1023) {
        report_error(c, loc,
                     "argument value %lld is outside the valid range [0, 1023]",
                     static_cast<long long>(mask));
        return node_error_new(c, loc);
    }
    uint32_t a = lowering_once(c, node_rvalue(c, args[0]), &pre);
    IdList unary;
    id_list_init(c, &unary);
    id_list_append(&unary, node_rvalue(c, a));
    uint32_t sign = builtin_node_new(c, BuiltinId::Signbit,
                                     type_basic(AstTypeKind::Int), loc, &unary);
    /* Each pair is the negative/positive membership bit, except NaNs,
		 * whose class is determined by the quiet bit rather than their sign. */
    const std::array<std::array<int, 2>, 5> bits = {
        {{0, 1}, {2, 9}, {3, 8}, {4, 7}, {5, 6}}};
    std::array<uint32_t, 5> member;
    for (uint32_t i = 0; i < 5; i++) {
        uint32_t neg =
            node_integer_new(c, !!(mask & (static_cast<I128>(1) << bits[i][0])),
                             type_basic(AstTypeKind::Int), loc);
        uint32_t pos =
            node_integer_new(c, !!(mask & (static_cast<I128>(1) << bits[i][1])),
                             type_basic(AstTypeKind::Int), loc);
        uint32_t cond =
            i ? sign
              : builtin_node_new(c, BuiltinId::Issignaling,
                                 type_basic(AstTypeKind::Int), loc, &unary);
        member[static_cast<size_t>(i)] =
            conditional_build(c, cond, neg, pos, loc);
    }
    uint32_t n = conditional_build(c, a, member[3], member[4], loc);
    const auto ids = std::to_array<const BuiltinId>(
        {BuiltinId::Isnan, BuiltinId::Isinf, BuiltinId::Isnormal});
    for (int i = 2; i >= 0; i--)
        n = conditional_build(c,
                              builtin_node_new(c, ids[static_cast<size_t>(i)],
                                               type_basic(AstTypeKind::Int),
                                               loc, &unary),
                              member[static_cast<size_t>(i)], n, loc);
    return lowering_sequence(c, pre, n);
}

uint32_t builtin_math_call_build(Context *c, const Builtin *b, uint32_t loc,
                                 bool *handled)
{
    IdList args;
    *handled = false;
    switch (b->id) {
    case BuiltinId::Isfpclass: {
        *handled = true;
        unsigned nargs = 2;

        builtin_arguments_parse(c, &args);
        if (args.size() != nargs) {
            builtin_arity_check(c, loc, nargs, &args);
            return node_error_new(c, loc);
        }
        return builtin_isfpclass_build(c, b, args.data(), loc);
    }
    case BuiltinId::Fpclassify: {
        *handled = true;
        builtin_arguments_parse(c, &args);
        if (args.size() != 6) {
            builtin_arity_check(c, loc, 6, &args);
            return node_error_new(c, loc);
        }
        if (!type_is_float(c, node_at(c, args[5])->ty)) {
            report_error(c, node_at(c, args[5])->loc,
                         "floating point classification requires argument "
                         "of floating point type (passed in '%s')",
                         tyname(c, node_at(c, args[5])->ty));
            return node_error_new(c, loc);
        }
        for (uint32_t i = 0; i < 5; i++) {
            c->cv_fn = 0;
            c->cv_arg = i;
            c->cv_callee = loc;
            args[i] = conversion_apply_as(c, conversion_decay(c, args[i]),
                                          type_basic(AstTypeKind::Int),
                                          ConversionContext::Argument, loc);
            if (node_is_error(c, args[i]))
                return node_error_new(c, loc);
        }
        return fpclassify_build(c, args.data(), loc);
    }
    default:
        return 0;
    }
}

/* abs, labs and llabs (name[0..length)) of an argument of their own type,
   computed here, as clang: x < 0 ? 0 - x : x; 0 for any other call */
uint32_t builtin_abs_build(Context *c, const char *name, size_t length,
                           uint32_t arg, uint32_t loc)
{
    struct Row {
        const char *name;
        AstTypeKind kind;
    };
    static constexpr auto functions =
        std::to_array<Row>({{.name = "abs", .kind = AstTypeKind::Int},
                            {.name = "labs", .kind = AstTypeKind::Long},
                            {.name = "llabs", .kind = AstTypeKind::LongLong}});

    for (const auto &f : functions) {
        if (strlen(f.name) != length || memcmp(f.name, name, length) ||
            type_kind(c, node_at(c, arg)->ty) != f.kind)
            continue;
        AstQualifiedType t = type_basic(f.kind);
        uint32_t pre = 0, x = lowering_once(c, arg, &pre);
        uint32_t neg = node_binary_new(c, lex::LexTokenMinus, t,
                                       node_integer_new(c, 0, t, loc), x, loc);
        uint32_t lt =
            node_binary_new(c, lex::LexTokenLess, type_basic(AstTypeKind::Int),
                            x, node_integer_new(c, 0, t, loc), loc);

        return lowering_sequence(c, pre, conditional_build(c, lt, neg, x, loc));
    }
    return 0;
}

} // namespace cc

} // extern "C++"
