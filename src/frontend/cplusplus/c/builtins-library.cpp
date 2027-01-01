/* vcc front end: builtins that are a library call in disguise (strncmp, narrowed and fast math, fabs/copysign); see builtin-table.c for where a builtin's other facts live */
module;

#include <string_view>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* A zero bound reads neither string, but all argument expressions still run. */
uint32_t builtin_strncmp_zero_fold(Context *c, const IdList *args, uint32_t loc)
{
    Value cv{};

    if (args->size() != 3 || !eval(c, (*args)[2], &cv) ||
        cv.kind != ValueKind::Integer || cv.i)
        return 0;
    uint32_t n = node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    for (int i = 2; i >= 0; i--)
        n = lowering_sequence(c, (*args)[i], n);
    return n;
}

/* Rounding a value promoted from float has an exact float result. Unlike
 * transcendental functions, narrowing these operations cannot double-round. */
uint32_t builtin_narrow_math_build(Context *c, const char *name, size_t len,
                                   uint32_t arg, uint32_t loc)
{
    if (!c->o->opt || node_at(c, arg)->op != AstNodeKind::Cast ||
        node_at(c, arg)->cast_kind() != AstCastKind::FloatToFloat ||
        type_kind(c, node_at(c, arg)->ty) != AstTypeKind::Double ||
        type_kind(c, node_at(c, node_at(c, arg)->a)->ty) != AstTypeKind::Float)
        return 0;
    if (!((len == 5 &&
           (!memcmp(name, "floor", 5) || !memcmp(name, "trunc", 5) ||
            !memcmp(name, "round", 5))) ||
          (len == 4 && !memcmp(name, "ceil", 4))))
        return 0;
    Value cv{};
    if (eval(c, arg, &cv))
        return 0; /* leave constant arguments to the existing libm fold */
    std::array<char, 32> target = {"__builtin_"};
    memcpy(target.data() + 10, name, len);
    target[10 + len] = 'f';
    target[11 + len] = 0;
    for (const Builtin *b = builtin_table_get(); b->name; b++) {
        if (strcmp(b->name, target.data()))
            continue;
        AstQualifiedType ft = builtin_type(c, b);
        uint32_t s = symbol_new(c, AstSymbolKind::Builtin, 0, ft, loc);
        c->syms[s].val = b - builtin_table_get();
        uint32_t fn = node_new(c, AstNodeKind::Variable, ft, loc);
        node_at(c, fn)->a = s;
        IdList args;
        id_list_init(c, &args);
        id_list_append(&args, node_at(c, arg)->a);
        uint32_t n =
            node_new(c, AstNodeKind::Call, type_basic(AstTypeKind::Float), loc);
        node_at(c, n)->a = conversion_decay(c, fn);
        node_at(c, n)->b = id_list_freeze(c, &args);
        node_at(c, n)->c = 1;
        return conversion_apply(c, n, type_basic(AstTypeKind::Double));
    }
    return 0;
}

/* fabs/copysign are representation operations: integer masks preserve both
 * signaling NaNs and signed zero. Anonymous locals evaluate each operand once. */
uint32_t builtin_fp_sign_build(Context *c, const char *name, size_t len,
                               AstQualifiedType ft, const IdList *args,
                               uint32_t loc)
{
    const std::string_view function(name, len);
    const bool copy = function.starts_with("copysign");
    const bool abs = function.starts_with("fabs");
    if (!copy && !abs)
        return 0;
    /* (the letter of its type in a signature) */
    std::string_view width = function;
    width.remove_prefix(copy ? 8 : 4);
    char letter = 0;
    AstTypeKind selected{};
    if (width.empty()) {
        letter = 'd';
        selected = AstTypeKind::Double;
    } else if (width == "f") {
        letter = 'f';
        selected = AstTypeKind::Float;
    } else if (width == "l") {
        letter = 'D';
        selected = AstTypeKind::LongDouble;
    } else if (width == "f128" && target_is_x86_64(c)) {
        letter = 'q';
        selected = AstTypeKind::Float128;
    } else {
        return 0;
    }
    const bool single = letter == 'f', quad = letter == 'q';
    const AstQualifiedType t = type_basic(selected);
    const std::array<char, 4> signature{letter, letter, copy ? letter : '\0'};
    if ((type_at(c, ft)->flags &
         (AstTypeFlagNoPrototype | AstTypeFlagVariadic)) ||
        args->size() != (copy ? 2 : 1) ||
        !type_is_compatible(
            c, ft, builtin_signature_function_type(c, signature.data())))
        return 0;
    Value a{}, b{};
    if (!builtin_has_effects(c, (*args)[0], true) && eval(c, (*args)[0], &a) &&
        a.kind == ValueKind::Float &&
        (!copy || (!builtin_has_effects(c, (*args)[1], true) &&
                   eval(c, (*args)[1], &b) && b.kind == ValueKind::Float))) {
        U128 q = a.ld ? a.q : common::softfloat_of_double(a.f);
        U128 sign = copy ? (b.ld ? b.q : common::softfloat_of_double(b.f)) &
                               (static_cast<U128>(1) << 127)
                         : 0;
        /* Keep the original constant node: converting through host double
		   would quiet or canonicalize a signaling NaN payload. */
        if (((q ^ sign) >> 127)) {
            return neg(c, (*args)[0]);
        }
        return (*args)[0];
    }
    if (letter == 'D')
        return 0;
    if (!target_is_x86_64(c) && c->o->target != pp::PpLinuxAarch64 &&
        c->o->target != pp::PpWinArm64)
        return 0;
    if (target_is_x86_64(c)
            ? !x64::x86_feature_has(x86_features_get(c, c->fn),
                                    single ? X86_FEATURE_SSE : X86_FEATURE_SSE2)
            : c->o->general_regs_only) {
        report_error(c, loc, "%s floating point is not supported",
                     "-mgeneral-regs-only:");
        return node_error_new(c, loc);
    }
    AstQualifiedType bits = type_basic(single ? AstTypeKind::UnsignedInt
                                       : quad ? AstTypeKind::Uint128
                                              : AstTypeKind::UnsignedLongLong);
    const unsigned sign_bit = single ? 31 : quad ? 127 : 63;
    const U128 sign = static_cast<U128>(1) << sign_bit;
    std::array<uint32_t, 2> tmp;
    std::array<uint32_t, 2> raw;
    std::array<uint32_t, 2> pre;
    for (uint32_t i = 0; i < args->size(); i++) {
        uint32_t s = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
        c->syms[s].sc = AstStorageClass::Auto;
        tmp[i] = node_new(c, AstNodeKind::Variable, t, loc);
        node_at(c, tmp[i])->a = s;
        node_at(c, tmp[i])->flags = AstNodeFlagLvalue;
        pre[i] = node_new_operands(c, AstNodeKind::Assign, t, loc, tmp[i],
                                   (*args)[i]);
        uint32_t ptr =
            cast_insert(c, address_of_build(c, tmp[i], loc),
                        type_pointer(c, bits), AstCastKind::PointerToPointer);
        raw[i] = node_new(c, AstNodeKind::Dereference, bits, loc);
        node_at(c, raw[i])->a = ptr;
        node_at(c, raw[i])->flags = AstNodeFlagLvalue;
    }
    uint32_t value = node_binary_new(
        c, lex::LexTokenAmpersand, bits, node_rvalue(c, raw[0]),
        node_integer_new(c, static_cast<I128>(sign - 1), bits, loc), loc);
    if (copy) {
        uint32_t source = node_binary_new(
            c, lex::LexTokenAmpersand, bits, node_rvalue(c, raw[1]),
            node_integer_new(c, static_cast<I128>(sign), bits, loc), loc);
        value = node_binary_new(c, lex::LexTokenPipe, bits, value, source, loc);
    }
    uint32_t result = lowering_sequence(
        c, node_new_operands(c, AstNodeKind::Assign, bits, loc, raw[0], value),
        node_rvalue(c, tmp[0]));
    if (copy)
        result = lowering_sequence(c, pre[1], result);
    result = lowering_sequence(c, pre[0], result);
    /* Retain fabs facts after its call has become representation operations.
	   This describes only the result; the comma operands still execute. */
    if (abs)
        node_at(c, result)->aux |= AstNodeCommaFpNonnegative;
    return result;
}

/* Full fast-math permits roots and short multiplication chains without
 * errno or strict rounding/exception preservation. Library identity is checked
 * by the caller; builtin spelling is an explicit request for these semantics. */
uint32_t builtin_fast_math_build(Context *c, const char *name, size_t len,
                                 AstQualifiedType ft, const IdList *args,
                                 uint32_t loc)
{
    if (!c->o->fast_math ||
        (!target_is_x86_64(c) && c->o->target != pp::PpLinuxAarch64 &&
         c->o->target != pp::PpWinArm64))
        return 0;
    bool power = len == 3 && !memcmp(name, "pow", 3);
    bool root = (len == 4 && !memcmp(name, "sqrt", 4)) ||
                (len == 5 && !memcmp(name, "sqrtf", 5));
    if (!power && !root)
        return 0;
    bool single = !power && len == 5;
    AstQualifiedType t =
        type_basic(single ? AstTypeKind::Float : AstTypeKind::Double);
    if ((type_at(c, ft)->flags &
         (AstTypeFlagNoPrototype | AstTypeFlagVariadic)) ||
        args->size() != (power ? 2 : 1) ||
        !type_is_compatible(c, ft,
                            builtin_signature_function_type(c, power ? "ddd"
                                                               : single
                                                                   ? "ff"
                                                                   : "dd")))
        return 0;
    Value exponent{};
    double e = 0.5;
    if (power) {
        if (builtin_has_effects(c, (*args)[1], true) ||
            !eval(c, (*args)[1], &exponent) ||
            exponent.kind != ValueKind::Float || exponent.ld)
            return 0;
        e = exponent.f;
        if (e != 0.25 && e != 0.5 &&
            !(e >= -64 && e <= 64 && e == static_cast<int>(e)))
            return 0;
    }
    if (target_is_x86_64(c)
            ? !x64::x86_feature_has(x86_features_get(c, c->fn),
                                    single ? X86_FEATURE_SSE : X86_FEATURE_SSE2)
            : c->o->general_regs_only) {
        report_error(c, loc, "%s floating point is not supported",
                     "-mgeneral-regs-only:");
        return node_error_new(c, loc);
    }
    if (e == 0.25 || e == 0.5) {
        IdList one;
        id_list_init(c, &one);
        id_list_append(&one, (*args)[0]);
        return builtin_node_new(
            c, e == 0.25 ? BuiltinId::FastRoot4 : BuiltinId::FastSqrt, t, loc,
            &one);
    }
    unsigned n = e < 0 ? static_cast<unsigned>(-e) : static_cast<unsigned>(e);
    std::array<uint32_t, 8> pre;
    uint32_t np = 0, value = (*args)[0],
             result = node_float_new(c, 1.0, t, loc);
    for (;;) {
        /* Every reusable factor is materialized, including the original base:
		 * volatile reads and calls occur once even for a zero exponent. */
        uint32_t s = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
        c->syms[s].sc = AstStorageClass::Auto;
        uint32_t tmp = node_new(c, AstNodeKind::Variable, t, loc);
        node_at(c, tmp)->a = s;
        node_at(c, tmp)->flags = AstNodeFlagLvalue;
        pre[np++] =
            node_new_operands(c, AstNodeKind::Assign, t, loc, tmp, value);
        value = node_rvalue(c, tmp);
        if (n & 1)
            result =
                node_binary_new(c, lex::LexTokenStar, t, result, value, loc);
        n >>= 1;
        if (!n)
            break;
        value = node_binary_new(c, lex::LexTokenStar, t, value, value, loc);
    }
    if (e < 0)
        result = node_binary_new(c, lex::LexTokenSlash, t,
                                 node_float_new(c, 1.0, t, loc), result, loc);
    while (np)
        result = lowering_sequence(c, pre[--np], result);
    return result;
}

bool is_microsoft_alloca(const Context *c, uint32_t id)
{
    return c->o->ms_extensions && identifier_length(id) == 7 &&
           !memcmp(identifier_string(id), "_alloca", 7);
}

bool has_type_of_alloca(Context *c, AstQualifiedType t)
{
    const Builtin *b = builtin_lookup(port::intern_cstr("__builtin_alloca"));
    return type_is_compatible(c, t, builtin_signature_function_type(c, b->sig));
}

/* a library function (name[0..length), its arguments converted, returning
   `result`) written as the builtin the front end already computes or as
   another library call, as clang does; 0 if it is not one */
uint32_t library_forward_build(Context *c, const char *name, size_t length,
                               AstQualifiedType result, const uint32_t *args,
                               uint32_t n, uint32_t loc)
{
    /* the arguments' kinds: p pointer, z integer, x _Complex;
       literal: only where every pointer argument is a string literal */
    struct Row {
        const char *name, *kinds;
        bool literal;
    };
    static constexpr auto functions = std::to_array<Row>(
        {{.name = "alloca", .kinds = "z", .literal = false},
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
         {.name = "mempcpy", .kinds = "ppz", .literal = false}});

    for (const auto &f : functions) {
        /* (alloca is no library function: computed at -O0 too, as clang) */
        if (!c->o->opt && strcmp(f.name, "alloca"))
            continue;
        if (strlen(f.name) != length || memcmp(f.name, name, length) ||
            strlen(f.kinds) != n)
            continue;
        for (uint32_t i = 0; i < n; i++) {
            AstQualifiedType t = node_at(c, args[i])->ty;
            AstTypeKind kind = type_kind(c, t);

            bool fits = f.kinds[i] == 'p'   ? kind == AstTypeKind::Pointer
                        : f.kinds[i] == 'z' ? type_is_integer(c, t)
                                            : type_is_complex(c, t);
            if (!fits)
                return 0;
            if (f.literal) {
                uint32_t a = args[i];

                while (node_at(c, a)->op == AstNodeKind::Cast)
                    a = node_at(c, a)->a;
                if (node_at(c, a)->op != AstNodeKind::String)
                    return 0;
            }
        }
        if (f.kinds[0] == 'x') {
            /* creal, cimag: the part; conj: the imaginary one negated */
            uint32_t pre = 0, z = lowering_once(c, args[0], &pre);
            uint32_t value = 0;

            if (f.name[1] == 'r')
                value = complex_part(c, z, 0);
            else if (f.name[1] == 'i')
                value = complex_part(c, z, 1);
            else {
                uint32_t im = complex_part(c, z, 1);

                value = complex_node_new(c, result, complex_part(c, z, 0),
                                         neg(c, im), loc);
            }
            return lowering_sequence(c, pre, value);
        }
        if (!strcmp(f.name, "strcmp")) {
            /* two literals: -1, 0 or 1, as clang */
            std::array<uint32_t, 2> string;

            for (uint32_t i = 0; i < 2; i++) {
                string[i] = args[i];
                while (node_at(c, string[i])->op == AstNodeKind::Cast)
                    string[i] = node_at(c, string[i])->a;
                if (c->strs[node_at(c, string[i])->a].esz != 1)
                    return 0;
            }
            int order = strcmp(c->strs[node_at(c, string[0])->a].s,
                               c->strs[node_at(c, string[1])->a].s);

            return node_integer_new(c, (order > 0) - (order < 0), result, loc);
        }
        if (!strcmp(f.name, "bzero")) {
            std::array<uint32_t, 3> set = {
                args[0],
                node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc),
                args[1]};

            return library_call_build(c, "__builtin_memset", set, loc);
        }
        if (!strcmp(f.name, "bcopy")) {
            std::array<uint32_t, 3> move = {args[1], args[0], args[2]};

            return library_call_build(c, "__builtin_memmove", move, loc);
        }
        if (!strcmp(f.name, "mempcpy")) {
            uint32_t pre = 0, count = lowering_once(c, args[2], &pre);
            std::array<uint32_t, 3> copy = {args[0], args[1], count};
            uint32_t end = library_call_build(c, "__builtin_memcpy", copy, loc);
            AstQualifiedType bytes =
                type_pointer(c, type_basic(AstTypeKind::Char));

            if (!end)
                return 0;
            end = node_binary_new(c, lex::LexTokenPlus, bytes,
                                  conversion_apply(c, end, bytes), count, loc);
            return lowering_sequence(c, pre, conversion_apply(c, end, result));
        }
        std::array<char, 32> builtin;

        snprintf(builtin.data(), sizeof builtin, "__builtin_%s", f.name);
        const Builtin *row = builtin_lookup(port::intern_cstr(builtin.data()));
        IdList operands;

        id_list_init(c, &operands);
        for (uint32_t i = 0; i < n; i++)
            id_list_append(&operands, args[i]);
        return builtin_node_new(c, row->id, result, loc, &operands);
    }
    return 0;
}

} // namespace cc

} // extern "C++"
