/* vcc front end: builtins that are a library call in disguise (strncmp, narrowed and fast math, fabs/copysign); see builtin-table.c for where a builtin's other facts live */
#include <array>
#include "cc-internal.h"
#include "frontend/c/ast-builder.h"

namespace cc
{

/* A zero bound reads neither string, but all argument expressions still run. */
CC_PRIVATE uint32_t builtin_strncmp_zero_fold(cc::Context *c,
                                              const cc::IdList *args,
                                              uint32_t loc)
{
    cc::Value cv;

    if (args->n != 3 || !cc::eval(c, args->v[2], &cv) ||
        cv.kind != cc::CC_VALUE_INTEGER || cv.i)
        return 0;
    uint32_t n =
        cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc);
    for (int i = 2; i >= 0; i--)
        n = cc::lowering_sequence(c, args->v[i], n);
    return n;
}

/* Rounding a value promoted from float has an exact float result. Unlike
 * transcendental functions, narrowing these operations cannot double-round. */
CC_PRIVATE uint32_t builtin_narrow_math_build(cc::Context *c, const char *name,
                                              size_t len, uint32_t arg,
                                              uint32_t loc)
{
    if (!c->o->opt || AST_NODE(arg)->op != cc::AST_NODE_CAST ||
        AST_NODE(arg)->aux != cc::AST_CAST_FLOAT_TO_FLOAT ||
        AST_TYPE_KIND(c, AST_NODE(arg)->ty) != cc::AST_TYPE_DOUBLE ||
        AST_TYPE_KIND(c, AST_NODE(AST_NODE(arg)->a)->ty) != cc::AST_TYPE_FLOAT)
        return 0;
    if (!((len == 5 &&
           (!memcmp(name, "floor", 5) || !memcmp(name, "trunc", 5) ||
            !memcmp(name, "round", 5))) ||
          (len == 4 && !memcmp(name, "ceil", 4))))
        return 0;
    cc::Value cv;
    if (cc::eval(c, arg, &cv))
        return 0; /* leave constant arguments to the existing libm fold */
    char target[32] = "__builtin_";
    memcpy(target + 10, name, len);
    target[10 + len] = 'f';
    target[11 + len] = 0;
    for (const cc::Builtin *b = cc::builtin_table_get(); b->name; b++) {
        if (strcmp(b->name, target))
            continue;
        cc::ast_qualified_type ft = cc::builtin_type(c, b);
        uint32_t s = cc::symbol_new(c, cc::AST_SYMBOL_BUILTIN, 0, ft, loc);
        c->syms[s].val = b - cc::builtin_table_get();
        uint32_t fn = cc::node_new(c, cc::AST_NODE_VARIABLE, ft, loc);
        AST_NODE(fn)->a = s;
        cc::IdList args;
        cc::id_list_init(&args);
        cc::id_list_append(c, &args, AST_NODE(arg)->a);
        uint32_t n = cc::node_new(c, cc::AST_NODE_CALL,
                                  cc::type_basic(cc::AST_TYPE_FLOAT), loc);
        AST_NODE(n)->a = cc::conversion_decay(c, fn);
        AST_NODE(n)->b = cc::id_list_freeze(c, &args);
        AST_NODE(n)->c = 1;
        return cc::conversion_apply(c, n, cc::type_basic(cc::AST_TYPE_DOUBLE));
    }
    return 0;
}

/* fabs/copysign are representation operations: integer masks preserve both
 * signaling NaNs and signed zero. Anonymous locals evaluate each operand once. */
CC_PRIVATE uint32_t builtin_fp_sign_build(cc::Context *c, const char *name,
                                          size_t len, cc::ast_qualified_type ft,
                                          const cc::IdList *args, uint32_t loc)
{
    bool copy = (len == 8 && !memcmp(name, "copysign", 8)) ||
                (len == 9 && (!memcmp(name, "copysignf", 9) ||
                              !memcmp(name, "copysignl", 9)));
    bool abs =
        (len == 4 && !memcmp(name, "fabs", 4)) ||
        (len == 5 && (!memcmp(name, "fabsf", 5) || !memcmp(name, "fabsl", 5)));
    if (!copy && !abs)
        return 0;
    bool single = name[len - 1] == 'f', extended = name[len - 1] == 'l';
    int selected;
    if (extended) {
        selected = cc::AST_TYPE_LONG_DOUBLE;
    } else if (single) {
        selected = cc::AST_TYPE_FLOAT;
    } else {
        selected = cc::AST_TYPE_DOUBLE;
    }
    cc::ast_qualified_type t = cc::type_basic(selected);
    if ((AST_TYPE(c, ft)->flags &
         (cc::AST_TYPE_FLAG_NO_PROTOTYPE | cc::AST_TYPE_FLAG_VARIADIC)) ||
        args->n != (copy ? 2 : 1) ||
        !cc::type_is_compatible(
            c, ft,
            cc::builtin_signature_function_type(c, copy ? (extended ? "DDD"
                                                           : single ? "fff"
                                                                    : "ddd")
                                                        : (extended ? "DD"
                                                           : single ? "ff"
                                                                    : "dd"))))
        return 0;
    cc::Value a, b;
    if (!cc::builtin_has_effects(c, args->v[0], true) &&
        cc::eval(c, args->v[0], &a) && a.kind == cc::CC_VALUE_FLOAT &&
        (!copy ||
         (!cc::builtin_has_effects(c, args->v[1], true) &&
          cc::eval(c, args->v[1], &b) && b.kind == cc::CC_VALUE_FLOAT))) {
        u128 q;
        if (a.ld) {
            q = a.q;
        } else {
            q = common::softfloat_of_double(a.f);
        }
        u128 sign;
        if (copy) {
            sign = (b.ld ? b.q : common::softfloat_of_double(b.f)) &
                   (static_cast<u128>(1) << 127);
        } else {
            sign = 0;
        }
        /* Keep the original constant node: converting through host double
		   would quiet or canonicalize a signaling NaN payload. */
        if (((q ^ sign) >> 127)) {
            return cc::neg(c, args->v[0]);
        } else {
            return args->v[0];
        }
    }
    if (extended)
        return 0;
    if (!CC_X86_64(c) && c->o->target != pp::PP_LINUX_AARCH64)
        return 0;
    if (CC_X86_64(c)
            ? !x86_feature_has(cc::x86_features_get(c, c->fn),
                               single ? X86_FEATURE_SSE : X86_FEATURE_SSE2)
            : c->o->general_regs_only) {
        cc::report_error(c, loc, "%s floating point is not supported",
                         "-mgeneral-regs-only:");
        return cc::node_error_new(c, loc);
    }
    int selected_2;
    if (single) {
        selected_2 = cc::AST_TYPE_UNSIGNED_INT;
    } else {
        selected_2 = cc::AST_TYPE_UNSIGNED_LONG_LONG;
    }
    cc::ast_qualified_type bits = cc::type_basic(selected_2);
    i128 sign = static_cast<i128>(1) << (single ? 31 : 63);
    std::array<uint32_t, 2> tmp;
    std::array<uint32_t, 2> raw;
    std::array<uint32_t, 2> pre;
    for (uint32_t i = 0; i < args->n; i++) {
        uint32_t s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, t, loc);
        c->syms[s].sc = cc::AST_STORAGE_AUTO;
        tmp[i] = cc::node_new(c, cc::AST_NODE_VARIABLE, t, loc);
        AST_NODE(tmp[i])->a = s;
        AST_NODE(tmp[i])->flags = cc::AST_NODE_FLAG_LVALUE;
        pre[i] = cc::node_new_operands(c, cc::AST_NODE_ASSIGN, t, loc, tmp[i],
                                       args->v[i]);
        uint32_t ptr = cc::cast_insert(c, cc::address_of_build(c, tmp[i], loc),
                                       cc::type_pointer(c, bits),
                                       cc::AST_CAST_POINTER_TO_POINTER);
        raw[i] = cc::node_new(c, cc::AST_NODE_DEREFERENCE, bits, loc);
        AST_NODE(raw[i])->a = ptr;
        AST_NODE(raw[i])->flags = cc::AST_NODE_FLAG_LVALUE;
    }
    uint32_t value = cc::node_binary_new(
        c, lex::LEX_TOKEN_AMPERSAND, bits, cc::node_rvalue(c, raw[0]),
        cc::node_integer_new(c, sign - 1, bits, loc), loc);
    if (copy) {
        uint32_t source = cc::node_binary_new(
            c, lex::LEX_TOKEN_AMPERSAND, bits, cc::node_rvalue(c, raw[1]),
            cc::node_integer_new(c, sign, bits, loc), loc);
        value = cc::node_binary_new(c, lex::LEX_TOKEN_PIPE, bits, value, source,
                                    loc);
    }
    uint32_t result = cc::lowering_sequence(
        c,
        cc::node_new_operands(c, cc::AST_NODE_ASSIGN, bits, loc, raw[0], value),
        cc::node_rvalue(c, tmp[0]));
    if (copy)
        result = cc::lowering_sequence(c, pre[1], result);
    result = cc::lowering_sequence(c, pre[0], result);
    /* Retain fabs facts after its call has become representation operations.
	   This describes only the result; the comma operands still execute. */
    if (abs)
        AST_NODE(result)->aux |= cc::AST_NODE_COMMA_FP_NONNEGATIVE;
    return result;
}

/* Full fast-math permits roots and short multiplication chains without
 * errno or strict rounding/exception preservation. Library identity is checked
 * by the caller; builtin spelling is an explicit request for these semantics. */
CC_PRIVATE uint32_t builtin_fast_math_build(cc::Context *c, const char *name,
                                            size_t len,
                                            cc::ast_qualified_type ft,
                                            const cc::IdList *args,
                                            uint32_t loc)
{
    if (!c->o->fast_math ||
        (!CC_X86_64(c) && c->o->target != pp::PP_LINUX_AARCH64))
        return 0;
    bool power = len == 3 && !memcmp(name, "pow", 3);
    bool root = (len == 4 && !memcmp(name, "sqrt", 4)) ||
                (len == 5 && !memcmp(name, "sqrtf", 5));
    if (!power && !root)
        return 0;
    bool single = !power && len == 5;
    int selected;
    if (single) {
        selected = cc::AST_TYPE_FLOAT;
    } else {
        selected = cc::AST_TYPE_DOUBLE;
    }
    cc::ast_qualified_type t = cc::type_basic(selected);
    if ((AST_TYPE(c, ft)->flags &
         (cc::AST_TYPE_FLAG_NO_PROTOTYPE | cc::AST_TYPE_FLAG_VARIADIC)) ||
        args->n != (power ? 2 : 1) ||
        !cc::type_is_compatible(
            c, ft,
            cc::builtin_signature_function_type(c, power    ? "ddd"
                                                   : single ? "ff"
                                                            : "dd")))
        return 0;
    cc::Value exponent;
    double e = 0.5;
    if (power) {
        if (cc::builtin_has_effects(c, args->v[1], true) ||
            !cc::eval(c, args->v[1], &exponent) ||
            exponent.kind != cc::CC_VALUE_FLOAT || exponent.ld)
            return 0;
        e = exponent.f;
        if (e != 0.25 && e != 0.5 &&
            !(e >= -64 && e <= 64 && e == static_cast<int>(e)))
            return 0;
    }
    if (CC_X86_64(c)
            ? !x86_feature_has(cc::x86_features_get(c, c->fn),
                               single ? X86_FEATURE_SSE : X86_FEATURE_SSE2)
            : c->o->general_regs_only) {
        cc::report_error(c, loc, "%s floating point is not supported",
                         "-mgeneral-regs-only:");
        return cc::node_error_new(c, loc);
    }
    if (e == 0.25 || e == 0.5) {
        cc::IdList one;
        cc::id_list_init(&one);
        cc::id_list_append(c, &one, args->v[0]);
        int selected_2;
        if (e == 0.25) {
            selected_2 = cc::CC_BUILTIN_FAST_ROOT4;
        } else {
            selected_2 = cc::CC_BUILTIN_FAST_SQRT;
        }
        return cc::builtin_node_new(c, selected_2, t, loc, &one);
    }
    unsigned n;
    if (e < 0) {
        n = static_cast<unsigned>(-e);
    } else {
        n = static_cast<unsigned>(e);
    }
    uint32_t pre[8], np = 0, value = args->v[0],
                     result = cc::node_float_new(c, 1.0, t, loc);
    for (;;) {
        /* Every reusable factor is materialized, including the original base:
		 * volatile reads and calls occur once even for a zero exponent. */
        uint32_t s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, t, loc);
        c->syms[s].sc = cc::AST_STORAGE_AUTO;
        uint32_t tmp = cc::node_new(c, cc::AST_NODE_VARIABLE, t, loc);
        AST_NODE(tmp)->a = s;
        AST_NODE(tmp)->flags = cc::AST_NODE_FLAG_LVALUE;
        pre[np++] =
            cc::node_new_operands(c, cc::AST_NODE_ASSIGN, t, loc, tmp, value);
        value = cc::node_rvalue(c, tmp);
        if (n & 1)
            result = cc::node_binary_new(c, lex::LEX_TOKEN_STAR, t, result,
                                         value, loc);
        n >>= 1;
        if (!n)
            break;
        value =
            cc::node_binary_new(c, lex::LEX_TOKEN_STAR, t, value, value, loc);
    }
    if (e < 0)
        result = cc::node_binary_new(c, lex::LEX_TOKEN_SLASH, t,
                                     cc::node_float_new(c, 1.0, t, loc), result,
                                     loc);
    while (np)
        result = cc::lowering_sequence(c, pre[--np], result);
    return result;
}

/* a library function (name[0..length), its arguments converted, returning
   `result`) written as the builtin the front end already computes or as
   another library call, as clang does; 0 if it is not one */
CC_PRIVATE uint32_t library_forward_build(cc::Context *c, const char *name,
                                          size_t length,
                                          cc::ast_qualified_type result,
                                          const uint32_t *args, uint32_t n,
                                          uint32_t loc)
{
    /* the arguments' kinds: p pointer, z integer, x _Complex;
       literal: only where every pointer argument is a string literal */
    static const struct {
        const char *name, *kinds;
        bool literal;
    } functions[] = {{.name = "alloca", .kinds = "z", .literal = false},
                     {.name = "creal", .kinds = "x", .literal = false},
                     {.name = "crealf", .kinds = "x", .literal = false},
                     {.name = "cimag", .kinds = "x", .literal = false},
                     {.name = "cimagf", .kinds = "x", .literal = false},
                     {.name = "conj", .kinds = "x", .literal = false},
                     {.name = "conjf", .kinds = "x", .literal = false},
                     {.name = "strlen", .kinds = "p", .literal = true},
                     {.name = "strcmp", .kinds = "pp", .literal = true},
                     {.name = "bzero", .kinds = "pz", .literal = false},
                     {.name = "bcopy", .kinds = "ppz", .literal = false},
                     {.name = "mempcpy", .kinds = "ppz", .literal = false}};

    for (const auto &f : functions) {
        /* (alloca is no library function: computed at -O0 too, as clang) */
        if (!c->o->opt && strcmp(f.name, "alloca"))
            continue;
        if (strlen(f.name) != length || memcmp(f.name, name, length) ||
            strlen(f.kinds) != n)
            continue;
        for (uint32_t i = 0; i < n; i++) {
            cc::ast_qualified_type t = AST_NODE(args[i])->ty;
            int kind = AST_TYPE_KIND(c, t);
            bool fits = false;

            if (f.kinds[i] == 'p')
                fits = kind == cc::AST_TYPE_POINTER;
            else if (f.kinds[i] == 'z')
                fits = cc::type_is_integer(c, t);
            else
                fits = cc::type_is_complex(c, t);
            if (!fits)
                return 0;
            if (f.literal) {
                uint32_t a = args[i];

                while (AST_NODE(a)->op == cc::AST_NODE_CAST)
                    a = AST_NODE(a)->a;
                if (AST_NODE(a)->op != cc::AST_NODE_STRING)
                    return 0;
            }
        }
        if (f.kinds[0] == 'x') {
            /* creal, cimag: the part; conj: the imaginary one negated */
            uint32_t pre, z = cc::lowering_once(c, args[0], &pre);
            uint32_t value;

            if (f.name[1] == 'r')
                value = cc::complex_part(c, z, 0);
            else if (f.name[1] == 'i')
                value = cc::complex_part(c, z, 1);
            else {
                uint32_t im = cc::complex_part(c, z, 1);

                value = cc::complex_node_new(
                    c, result, cc::complex_part(c, z, 0), cc::neg(c, im), loc);
            }
            return cc::lowering_sequence(c, pre, value);
        }
        if (!strcmp(f.name, "strcmp")) {
            /* two literals: -1, 0 or 1, as clang */
            std::array<uint32_t, 2> string;

            for (uint32_t i = 0; i < 2; i++) {
                string[i] = args[i];
                while (AST_NODE(string[i])->op == cc::AST_NODE_CAST)
                    string[i] = AST_NODE(string[i])->a;
                if (c->strs[AST_NODE(string[i])->a].esz != 1)
                    return 0;
            }
            int order = strcmp(c->strs[AST_NODE(string[0])->a].s,
                               c->strs[AST_NODE(string[1])->a].s);

            return cc::node_integer_new(c, (order > 0) - (order < 0), result,
                                        loc);
        }
        if (!strcmp(f.name, "bzero")) {
            uint32_t set[3] = {args[0],
                               cc::node_integer_new(
                                   c, 0, cc::type_basic(cc::AST_TYPE_INT), loc),
                               args[1]};

            return cc::library_call_build(c, "__builtin_memset", set, loc);
        }
        if (!strcmp(f.name, "bcopy")) {
            uint32_t move[3] = {args[1], args[0], args[2]};

            return cc::library_call_build(c, "__builtin_memmove", move, loc);
        }
        if (!strcmp(f.name, "mempcpy")) {
            uint32_t pre, count = cc::lowering_once(c, args[2], &pre);
            uint32_t copy[3] = {args[0], args[1], count};
            uint32_t end =
                cc::library_call_build(c, "__builtin_memcpy", copy, loc);
            cc::ast_qualified_type bytes =
                cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_CHAR));

            if (!end)
                return 0;
            end = cc::node_binary_new(c, lex::LEX_TOKEN_PLUS, bytes,
                                      cc::conversion_apply(c, end, bytes),
                                      count, loc);
            return cc::lowering_sequence(c, pre,
                                         cc::conversion_apply(c, end, result));
        }
        std::array<char, 32> builtin;

        snprintf(builtin.data(), sizeof builtin, "__builtin_%s", f.name);
        return cc::ast_builder_builtin_call(
            c, builtin.data(), strlen(builtin.data()), result, args, n);
    }
    return 0;
}

} // namespace cc
