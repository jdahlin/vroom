/* vcc front end: the C library's functions of a _Float16 and a __float128, __builtin_sinf16 and __builtin_sinf128: known by their names' suffix, not by a row each */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* The functions that are not of one number and a number, with their types: T
   the number's, P a pointer to it, I an int *; the rest are a signature's
   letters (builtin_signature_type). */
struct SizedFloatFunction {
    std::string_view name;
    const char *signature;
};

static constexpr auto sized_float_functions = std::to_array<SizedFloatFunction>(
    {{.name = "atan2", .signature = "TTT"},
     {.name = "copysign", .signature = "TTT"},
     {.name = "fdim", .signature = "TTT"},
     {.name = "fma", .signature = "TTTT"},
     {.name = "fmax", .signature = "TTT"},
     {.name = "fmaximum_num", .signature = "TTT"},
     {.name = "fmin", .signature = "TTT"},
     {.name = "fminimum_num", .signature = "TTT"},
     {.name = "fmod", .signature = "TTT"},
     {.name = "frexp", .signature = "TTI"},
     {.name = "huge_val", .signature = "T"},
     {.name = "hypot", .signature = "TTT"},
     {.name = "ilogb", .signature = "iT"},
     {.name = "inf", .signature = "T"},
     {.name = "ldexp", .signature = "TTi"},
     {.name = "llrint", .signature = "wT"},
     {.name = "llround", .signature = "wT"},
     {.name = "lrint", .signature = "lT"},
     {.name = "lround", .signature = "lT"},
     {.name = "modf", .signature = "TTP"},
     {.name = "nan", .signature = "TS"},
     {.name = "nans", .signature = "TS"},
     {.name = "nextafter", .signature = "TTT"},
     {.name = "nexttoward", .signature = "TTT"},
     {.name = "pow", .signature = "TTT"},
     {.name = "remainder", .signature = "TTT"},
     {.name = "remquo", .signature = "TTTI"},
     {.name = "scalbln", .signature = "TTl"},
     {.name = "scalbn", .signature = "TTi"},
     {.name = "sincos", .signature = "vTPP"}});

/* the function's name without __builtin_ and `suffix`, empty: another name,
   whose float's function there is not (__builtin_neon_vabdh_f16) */
static std::string_view sized_float_name(std::string_view name,
                                         std::string_view suffix)
{
    constexpr std::string_view prefix = "__builtin_";
    std::array<char, 64> single = {};
    if (!name.starts_with(prefix) || !name.ends_with(suffix) ||
        name.size() >= single.size() || !builtin_stub_named(name, 3u))
        return {};
    name.remove_suffix(suffix.size());
    memcpy(single.data(), name.data(), name.size());
    single[name.size()] = 'f';
    if (!builtin_is_known(single.data()))
        return {};
    name.remove_prefix(prefix.size());
    return name;
}

bool ast_builder_sized_float_is_known(std::string_view name)
{
    return !sized_float_name(name, "f16").empty() ||
           !sized_float_name(name, "f128").empty();
}

static AstQualifiedType sized_float_type(Context *c, std::string_view name,
                                         AstTypeKind number)
{
    const char *signature = "TT";
    for (const SizedFloatFunction &function : sized_float_functions)
        if (function.name == name)
            signature = function.signature;
    std::array<AstQualifiedType, 4> types = {};
    uint32_t n = 0;
    for (const char *letter = signature; *letter; letter++) {
        AstQualifiedType t = type_basic(number);
        if (*letter == 'P')
            t = type_pointer(c, t);
        else if (*letter == 'I')
            t = type_pointer(c, type_basic(AstTypeKind::Int));
        else if (*letter != 'T')
            t = builtin_signature_type(c, *letter);
        types[n++] = t;
    }
    return type_function(c, types[0], types.data() + 1, n - 1, 0);
}

/* the C library's function a __builtin_ name of a __float128 is, its type; 0:
   the name is another's */
AstQualifiedType library_float128_type(Context *c, uint32_t id)
{
    const std::string_view name = sized_float_name(identifier_text(id), "f128");
    if (name.empty() || name == "inf" || name == "huge_val" ||
        name.starts_with("nan") || !target_is_x86_64(c))
        return 0;
    return sized_float_type(c, name, AstTypeKind::Float128);
}

/* A call of a _Float16's function: the float's, whose result is rounded, as
   clang's; and the constants of both types.  0: another name */
uint32_t builtin_sized_float_build(Context *c, uint32_t id, uint32_t loc)
{
    AstTypeKind number = AstTypeKind::Float16;
    std::string_view name = sized_float_name(identifier_text(id), "f16");
    if (name.empty() && target_is_x86_64(c)) {
        number = AstTypeKind::Float128;
        name = sized_float_name(identifier_text(id), "f128");
    }
    if (name.empty())
        return 0;
    const AstQualifiedType ft = sized_float_type(c, name, number);
    const uint32_t np = type_at(c, ft)->n;
    const uint32_t first = type_at(c, ft)->aux;
    const AstQualifiedType result = type_at(c, ft)->base;
    static constexpr std::array<const char *, 3> names = {"__a", "__b", "__c"};
    std::array<BodyArgument, 3> bound = {};
    IdList args;
    builtin_arguments_parse(c, &args);
    if (args.size() != np) {
        builtin_arity_check(c, loc, np, &args);
        return node_error_new(c, loc);
    }
    for (uint32_t i = 0; i < np; i++) {
        c->cv_fn = 0;
        c->cv_arg = i;
        c->cv_callee = loc;
        const uint32_t value = conversion_apply_as(
            c, conversion_decay(c, args[i]), c->types.params[first + i],
            ConversionContext::Argument, loc);
        if (node_is_error(c, value))
            return value;
        bound[i] = {.name = names[i], .value = value, .is_operand = false};
    }
    std::array<char, 128> text;
    if (name == "nans") {
        /* its bits: a conversion would quiet it.  No payload is the highest
           bit below the quiet one */
        uint32_t string = args[0];
        while (node_at(c, string)->op == AstNodeKind::Cast)
            string = node_at(c, string)->a;
        if (node_at(c, string)->op != AstNodeKind::String ||
            c->strs[node_at(c, string)->a].esz != 1)
            return 0;
        const unsigned long long payload =
            strtoull(c->strs[node_at(c, string)->a].s, {}, 0);
        if (number == AstTypeKind::Float16)
            snprintf(text.data(), text.size(),
                     "({ union { unsigned short __i; _Float16 __f; } __u = "
                     "{%#llx}; __u.__f; })",
                     0x7c00ULL | (payload & 0x1ff ? payload & 0x1ff : 0x100));
        else
            snprintf(text.data(), text.size(),
                     "({ union { unsigned long long __i[2]; __float128 __f; } "
                     "__u = {{%#llx, %#llx}}; __u.__f; })",
                     payload,
                     0x7fff000000000000ULL | (payload ? 0 : 0x400000000000ULL));
    } else if (name == "sincos") {
        snprintf(text.data(), text.size(),
                 "({ float __s, __o; __builtin_sincosf(__a, &__s, &__o); "
                 "*__b = __s; *__c = __o; })");
    } else if (name == "canonicalize") {
        snprintf(text.data(), text.size(), "__a * 1.0f");
    } else {
        static constexpr std::array<const char *, 4> passed = {
            "", "__a", "__a, __b", "__a, __b, __c"};
        snprintf(text.data(), text.size(), "__builtin_%.*sf(%s)",
                 static_cast<int>(name.size()), name.data(), passed[np]);
    }
    return body_call_build(c, text.data(), common::vspan(bound.data(), np),
                           result, loc);
}

} // namespace cc

} // extern "C++"
