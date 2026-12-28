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
    cc::Value cv{};

    if (args->size() != 3 || !cc::eval(c, (*args)[2], &cv) ||
        cv.kind != cc::CcValueInteger || cv.i)
        return 0;
    uint32_t n =
        cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    for (int i = 2; i >= 0; i--)
        n = cc::lowering_sequence(c, (*args)[i], n);
    return n;
}

/* Rounding a value promoted from float has an exact float result. Unlike
 * transcendental functions, narrowing these operations cannot double-round. */
CC_PRIVATE uint32_t builtin_narrow_math_build(cc::Context *c, const char *name,
                                              size_t len, uint32_t arg,
                                              uint32_t loc)
{
    if (!c->o->opt || cc::node_at(c, arg)->op != cc::AstNodeCast ||
        cc::node_at(c, arg)->aux != cc::AstCastFloatToFloat ||
        cc::type_kind(c, cc::node_at(c, arg)->ty) != cc::AstTypeDouble ||
        cc::type_kind(c, cc::node_at(c, cc::node_at(c, arg)->a)->ty) !=
            cc::AstTypeFloat)
        return 0;
    if (!((len == 5 &&
           (!memcmp(name, "floor", 5) || !memcmp(name, "trunc", 5) ||
            !memcmp(name, "round", 5))) ||
          (len == 4 && !memcmp(name, "ceil", 4))))
        return 0;
    cc::Value cv{};
    if (cc::eval(c, arg, &cv))
        return 0; /* leave constant arguments to the existing libm fold */
    char target[32] = "__builtin_";
    memcpy(target + 10, name, len);
    target[10 + len] = 'f';
    target[11 + len] = 0;
    for (const cc::Builtin *b = cc::builtin_table_get(); b->name; b++) {
        if (strcmp(b->name, target))
            continue;
        cc::AstQualifiedType ft = cc::builtin_type(c, b);
        uint32_t s = cc::symbol_new(c, cc::AstSymbolBuiltin, 0, ft, loc);
        c->syms[s].val = b - cc::builtin_table_get();
        uint32_t fn = cc::node_new(c, cc::AstNodeVariable, ft, loc);
        cc::node_at(c, fn)->a = s;
        cc::IdList args;
        cc::id_list_init(c, &args);
        cc::id_list_append(&args, cc::node_at(c, arg)->a);
        uint32_t n = cc::node_new(c, cc::AstNodeCall,
                                  cc::type_basic(cc::AstTypeFloat), loc);
        cc::node_at(c, n)->a = cc::conversion_decay(c, fn);
        cc::node_at(c, n)->b = cc::id_list_freeze(c, &args);
        cc::node_at(c, n)->c = 1;
        return cc::conversion_apply(c, n, cc::type_basic(cc::AstTypeDouble));
    }
    return 0;
}

/* fabs/copysign are representation operations: integer masks preserve both
 * signaling NaNs and signed zero. Anonymous locals evaluate each operand once. */
CC_PRIVATE uint32_t builtin_fp_sign_build(cc::Context *c, const char *name,
                                          size_t len, cc::AstQualifiedType ft,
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
    int selected = 0;
    if (extended) {
        selected = cc::AstTypeLongDouble;
    } else if (single) {
        selected = cc::AstTypeFloat;
    } else {
        selected = cc::AstTypeDouble;
    }
    cc::AstQualifiedType t = cc::type_basic(selected);
    if ((cc::type_at(c, ft)->flags &
         (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) ||
        args->size() != (copy ? 2 : 1) ||
        !cc::type_is_compatible(
            c, ft,
            cc::builtin_signature_function_type(c, copy ? (extended ? "DDD"
                                                           : single ? "fff"
                                                                    : "ddd")
                                                        : (extended ? "DD"
                                                           : single ? "ff"
                                                                    : "dd"))))
        return 0;
    cc::Value a{}, b{};
    if (!cc::builtin_has_effects(c, (*args)[0], true) &&
        cc::eval(c, (*args)[0], &a) && a.kind == cc::CcValueFloat &&
        (!copy ||
         (!cc::builtin_has_effects(c, (*args)[1], true) &&
          cc::eval(c, (*args)[1], &b) && b.kind == cc::CcValueFloat))) {
        U128 q = 0;
        if (a.ld) {
            q = a.q;
        } else {
            q = common::softfloat_of_double(a.f);
        }
        U128 sign = 0;
        if (copy) {
            sign = (b.ld ? b.q : common::softfloat_of_double(b.f)) &
                   (static_cast<U128>(1) << 127);
        } else {
            sign = 0;
        }
        /* Keep the original constant node: converting through host double
		   would quiet or canonicalize a signaling NaN payload. */
        if (((q ^ sign) >> 127)) {
            return cc::neg(c, (*args)[0]);
        }
        return (*args)[0];
    }
    if (extended)
        return 0;
    if (!cc::target_is_x86_64(c) && c->o->target != pp::PpLinuxAarch64)
        return 0;
    if (cc::target_is_x86_64(c)
            ? !x86_feature_has(cc::x86_features_get(c, c->fn),
                               single ? X86_FEATURE_SSE : X86_FEATURE_SSE2)
            : c->o->general_regs_only) {
        cc::report_error(c, loc, "%s floating point is not supported",
                         "-mgeneral-regs-only:");
        return cc::node_error_new(c, loc);
    }
    int selected_2 = 0;
    if (single) {
        selected_2 = cc::AstTypeUnsignedInt;
    } else {
        selected_2 = cc::AstTypeUnsignedLongLong;
    }
    cc::AstQualifiedType bits = cc::type_basic(selected_2);
    I128 sign = static_cast<I128>(1) << (single ? 31 : 63);
    std::array<uint32_t, 2> tmp;
    std::array<uint32_t, 2> raw;
    std::array<uint32_t, 2> pre;
    for (uint32_t i = 0; i < args->size(); i++) {
        uint32_t s = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
        c->syms[s].sc = cc::AstStorageAuto;
        tmp[i] = cc::node_new(c, cc::AstNodeVariable, t, loc);
        cc::node_at(c, tmp[i])->a = s;
        cc::node_at(c, tmp[i])->flags = cc::AstNodeFlagLvalue;
        pre[i] = cc::node_new_operands(c, cc::AstNodeAssign, t, loc, tmp[i],
                                       (*args)[i]);
        uint32_t ptr = cc::cast_insert(c, cc::address_of_build(c, tmp[i], loc),
                                       cc::type_pointer(c, bits),
                                       cc::AstCastPointerToPointer);
        raw[i] = cc::node_new(c, cc::AstNodeDereference, bits, loc);
        cc::node_at(c, raw[i])->a = ptr;
        cc::node_at(c, raw[i])->flags = cc::AstNodeFlagLvalue;
    }
    uint32_t value = cc::node_binary_new(
        c, lex::LexTokenAmpersand, bits, cc::node_rvalue(c, raw[0]),
        cc::node_integer_new(c, sign - 1, bits, loc), loc);
    if (copy) {
        uint32_t source = cc::node_binary_new(
            c, lex::LexTokenAmpersand, bits, cc::node_rvalue(c, raw[1]),
            cc::node_integer_new(c, sign, bits, loc), loc);
        value =
            cc::node_binary_new(c, lex::LexTokenPipe, bits, value, source, loc);
    }
    uint32_t result = cc::lowering_sequence(
        c,
        cc::node_new_operands(c, cc::AstNodeAssign, bits, loc, raw[0], value),
        cc::node_rvalue(c, tmp[0]));
    if (copy)
        result = cc::lowering_sequence(c, pre[1], result);
    result = cc::lowering_sequence(c, pre[0], result);
    /* Retain fabs facts after its call has become representation operations.
	   This describes only the result; the comma operands still execute. */
    if (abs)
        cc::node_at(c, result)->aux |= cc::AstNodeCommaFpNonnegative;
    return result;
}

/* Full fast-math permits roots and short multiplication chains without
 * errno or strict rounding/exception preservation. Library identity is checked
 * by the caller; builtin spelling is an explicit request for these semantics. */
CC_PRIVATE uint32_t builtin_fast_math_build(cc::Context *c, const char *name,
                                            size_t len, cc::AstQualifiedType ft,
                                            const cc::IdList *args,
                                            uint32_t loc)
{
    if (!c->o->fast_math ||
        (!cc::target_is_x86_64(c) && c->o->target != pp::PpLinuxAarch64))
        return 0;
    bool power = len == 3 && !memcmp(name, "pow", 3);
    bool root = (len == 4 && !memcmp(name, "sqrt", 4)) ||
                (len == 5 && !memcmp(name, "sqrtf", 5));
    if (!power && !root)
        return 0;
    bool single = !power && len == 5;
    int selected = 0;
    if (single) {
        selected = cc::AstTypeFloat;
    } else {
        selected = cc::AstTypeDouble;
    }
    cc::AstQualifiedType t = cc::type_basic(selected);
    if ((cc::type_at(c, ft)->flags &
         (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) ||
        args->size() != (power ? 2 : 1) ||
        !cc::type_is_compatible(
            c, ft,
            cc::builtin_signature_function_type(c, power    ? "ddd"
                                                   : single ? "ff"
                                                            : "dd")))
        return 0;
    cc::Value exponent{};
    double e = 0.5;
    if (power) {
        if (cc::builtin_has_effects(c, (*args)[1], true) ||
            !cc::eval(c, (*args)[1], &exponent) ||
            exponent.kind != cc::CcValueFloat || exponent.ld)
            return 0;
        e = exponent.f;
        if (e != 0.25 && e != 0.5 &&
            !(e >= -64 && e <= 64 && e == static_cast<int>(e)))
            return 0;
    }
    if (cc::target_is_x86_64(c)
            ? !x86_feature_has(cc::x86_features_get(c, c->fn),
                               single ? X86_FEATURE_SSE : X86_FEATURE_SSE2)
            : c->o->general_regs_only) {
        cc::report_error(c, loc, "%s floating point is not supported",
                         "-mgeneral-regs-only:");
        return cc::node_error_new(c, loc);
    }
    if (e == 0.25 || e == 0.5) {
        cc::IdList one;
        cc::id_list_init(c, &one);
        cc::id_list_append(&one, (*args)[0]);
        int selected_2 = 0;
        if (e == 0.25) {
            selected_2 = cc::CcBuiltinFastRoot4;
        } else {
            selected_2 = cc::CcBuiltinFastSqrt;
        }
        return cc::builtin_node_new(c, selected_2, t, loc, &one);
    }
    unsigned n = 0;
    if (e < 0) {
        n = static_cast<unsigned>(-e);
    } else {
        n = static_cast<unsigned>(e);
    }
    uint32_t pre[8], np = 0, value = (*args)[0],
                     result = cc::node_float_new(c, 1.0, t, loc);
    for (;;) {
        /* Every reusable factor is materialized, including the original base:
		 * volatile reads and calls occur once even for a zero exponent. */
        uint32_t s = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
        c->syms[s].sc = cc::AstStorageAuto;
        uint32_t tmp = cc::node_new(c, cc::AstNodeVariable, t, loc);
        cc::node_at(c, tmp)->a = s;
        cc::node_at(c, tmp)->flags = cc::AstNodeFlagLvalue;
        pre[np++] =
            cc::node_new_operands(c, cc::AstNodeAssign, t, loc, tmp, value);
        value = cc::node_rvalue(c, tmp);
        if (n & 1)
            result = cc::node_binary_new(c, lex::LexTokenStar, t, result, value,
                                         loc);
        n >>= 1;
        if (!n)
            break;
        value = cc::node_binary_new(c, lex::LexTokenStar, t, value, value, loc);
    }
    if (e < 0)
        result = cc::node_binary_new(c, lex::LexTokenSlash, t,
                                     cc::node_float_new(c, 1.0, t, loc), result,
                                     loc);
    while (np)
        result = cc::lowering_sequence(c, pre[--np], result);
    return result;
}

CC_PRIVATE bool is_microsoft_alloca(const cc::Context *c, uint32_t id)
{
    return c->o->ms_extensions && cc::identifier_length(id) == 7 &&
           !memcmp(cc::identifier_string(id), "_alloca", 7);
}

CC_PRIVATE bool has_type_of_alloca(cc::Context *c, cc::AstQualifiedType t)
{
    const cc::Builtin *b =
        cc::builtin_lookup(port::intern_cstr("__builtin_alloca"));
    return cc::type_is_compatible(
        c, t, cc::builtin_signature_function_type(c, b->sig));
}

/* a library function (name[0..length), its arguments converted, returning
   `result`) written as the builtin the front end already computes or as
   another library call, as clang does; 0 if it is not one */
CC_PRIVATE uint32_t library_forward_build(cc::Context *c, const char *name,
                                          size_t length,
                                          cc::AstQualifiedType result,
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
            cc::AstQualifiedType t = cc::node_at(c, args[i])->ty;
            int kind = cc::type_kind(c, t);
            bool fits = false;

            if (f.kinds[i] == 'p')
                fits = kind == cc::AstTypePointer;
            else if (f.kinds[i] == 'z')
                fits = cc::type_is_integer(c, t);
            else
                fits = cc::type_is_complex(c, t);
            if (!fits)
                return 0;
            if (f.literal) {
                uint32_t a = args[i];

                while (cc::node_at(c, a)->op == cc::AstNodeCast)
                    a = cc::node_at(c, a)->a;
                if (cc::node_at(c, a)->op != cc::AstNodeString)
                    return 0;
            }
        }
        if (f.kinds[0] == 'x') {
            /* creal, cimag: the part; conj: the imaginary one negated */
            uint32_t pre = 0, z = cc::lowering_once(c, args[0], &pre);
            uint32_t value = 0;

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
                while (cc::node_at(c, string[i])->op == cc::AstNodeCast)
                    string[i] = cc::node_at(c, string[i])->a;
                if (c->strs[cc::node_at(c, string[i])->a].esz != 1)
                    return 0;
            }
            int order = strcmp(c->strs[cc::node_at(c, string[0])->a].s,
                               c->strs[cc::node_at(c, string[1])->a].s);

            return cc::node_integer_new(c, (order > 0) - (order < 0), result,
                                        loc);
        }
        if (!strcmp(f.name, "bzero")) {
            uint32_t set[3] = {
                args[0],
                cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc),
                args[1]};

            return cc::library_call_build(c, "__builtin_memset", set, loc);
        }
        if (!strcmp(f.name, "bcopy")) {
            uint32_t move[3] = {args[1], args[0], args[2]};

            return cc::library_call_build(c, "__builtin_memmove", move, loc);
        }
        if (!strcmp(f.name, "mempcpy")) {
            uint32_t pre = 0, count = cc::lowering_once(c, args[2], &pre);
            uint32_t copy[3] = {args[0], args[1], count};
            uint32_t end =
                cc::library_call_build(c, "__builtin_memcpy", copy, loc);
            cc::AstQualifiedType bytes =
                cc::type_pointer(c, cc::type_basic(cc::AstTypeChar));

            if (!end)
                return 0;
            end = cc::node_binary_new(c, lex::LexTokenPlus, bytes,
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
