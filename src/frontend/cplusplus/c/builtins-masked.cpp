/* vcc front end: clang's loads and stores of the lanes a mask of bool has: __builtin_masked_load, _store, _expand_load, _compress_store, _gather and _scatter, as bodies (builtin-body.cpp) */
module;

#include <array>
#include <stdint.h>
#include <string_view>
#include "common/buffer.h"
#include "common/owned-array.h"
#include "common/print.h"
#include "common/span.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* The arguments: the mask, the indices of a gather or a scatter, the value of
   a store, the pointer to a lane, and what a load gives where the mask has
   none, which may be left out (0 then, where clang's is undefined). */
struct MaskedAccess {
    std::string_view name;
    bool stores;
    bool indexed; /* lane I is at the index's lane I */
    bool packed;  /* the lanes the mask has are next to each other */
};

static constexpr auto masked_accesses = std::to_array<MaskedAccess>({
    {.name = "__builtin_masked_load",
     .stores = false,
     .indexed = false,
     .packed = false},
    {.name = "__builtin_masked_store",
     .stores = true,
     .indexed = false,
     .packed = false},
    {.name = "__builtin_masked_expand_load",
     .stores = false,
     .indexed = false,
     .packed = true},
    {.name = "__builtin_masked_compress_store",
     .stores = true,
     .indexed = false,
     .packed = true},
    {.name = "__builtin_masked_gather",
     .stores = false,
     .indexed = true,
     .packed = false},
    {.name = "__builtin_masked_scatter",
     .stores = true,
     .indexed = true,
     .packed = false},
});

static const char *masked_ordinal(uint32_t at)
{
    static constexpr std::array<const char *, 4> words = {"1st", "2nd", "3rd",
                                                          "4th"};
    return words[at];
}

static uint32_t vector_lanes(Context *c, AstQualifiedType t)
{
    const Ctype &vector = *type_at(c, t);
    if (vector.ext)
        return vector.ext;
    return static_cast<uint32_t>(vector.size / type_size(c, vector.base));
}

/* argument `at` is a vector of as many lanes as the mask */
static bool masked_vector_check(Context *c, const MaskedAccess &access,
                                const IdList &args, uint32_t at, uint32_t loc)
{
    const AstQualifiedType mask = node_at(c, args[0])->ty;
    const AstQualifiedType t = node_at(c, args[at])->ty;
    const uint32_t where = node_range(c, args[at]).b;
    if (!type_is_vector(c, t)) {
        report_error(c, where, "%s argument must be a vector",
                     masked_ordinal(at));
        return false;
    }
    if (vector_lanes(c, t) == vector_lanes(c, mask))
        return true;
    report_error(c, loc,
                 "all arguments to '%.*s' must have the same number of "
                 "elements (was '%s' and '%s')",
                 static_cast<int>(access.name.size()), access.name.data(),
                 tyname(c, mask), tyname(c, t));
    return false;
}

/* the arguments but what a load gives elsewhere */
static bool masked_arguments_check(Context *c, const MaskedAccess &access,
                                   const IdList &args, uint32_t pointer,
                                   uint32_t loc)
{
    const AstQualifiedType mask = node_at(c, args[0])->ty;
    if (!type_is_vector(c, mask) ||
        type_kind(c, type_at(c, mask)->base) != AstTypeKind::Bool) {
        report_error(c, node_range(c, args[0]).b,
                     "1st argument must be a vector of boolean types (was "
                     "'%s')",
                     tyname(c, mask));
        return false;
    }
    const AstQualifiedType p = node_at(c, args[pointer])->ty;
    AstQualifiedType lane = 0;
    if (type_is_pointer(c, p))
        lane = type_at(c, p)->base;
    if (!lane || !type_is_arithmetic(c, lane)) {
        report_error(c, node_range(c, args[pointer]).b,
                     "%s argument must be a scalar pointer",
                     masked_ordinal(pointer));
        return false;
    }
    if (access.indexed) {
        const AstQualifiedType index = node_at(c, args[1])->ty;
        if (!type_is_vector(c, index) ||
            !type_is_integer(c, type_at(c, index)->base)) {
            report_error(c, node_range(c, args[0]).b,
                         "%s argument must be a vector of integer types (was "
                         "'%s')",
                         masked_ordinal(1), tyname(c, index));
            return false;
        }
        if (!masked_vector_check(c, access, args, 1, loc))
            return false;
    }
    if (!access.stores)
        return true;
    if (!masked_vector_check(c, access, args, pointer - 1, loc))
        return false;
    const AstQualifiedType value =
        type_at(c, node_at(c, args[pointer - 1])->ty)->base;
    if (ast_type_qualifiers(lane) & AstQualifierConst) {
        const AstQualifiedType wanted =
            type_pointer(c, ast_type_unqualified(lane));
        report_error(c, node_range(c, args[pointer]).b,
                     "sending '%s' to parameter of incompatible type '%s': "
                     "type mismatch at %s parameter ('%s' vs '%s')",
                     tyname(c, p), tyname(c, wanted), masked_ordinal(pointer),
                     tyname(c, p), tyname(c, wanted));
        return false;
    }
    if (type_is_compatible(c, ast_type_unqualified(value),
                           ast_type_unqualified(lane)))
        return true;
    report_error(c, loc, "last two arguments to '%.*s' must have the same type",
                 static_cast<int>(access.name.size()), access.name.data());
    return false;
}

uint32_t builtin_masked_build(Context *c, const Builtin *b, uint32_t loc)
{
    const MaskedAccess *found = {};
    for (const MaskedAccess &row : masked_accesses)
        if (row.name == b->name)
            found = &row;
    if (!found)
        VBUG("no such access of a mask's lanes");
    const MaskedAccess &access = *found;
    IdList args;
    builtin_arguments_parse(c, &args);
    uint32_t pointer = 1;
    if (access.stores)
        pointer++;
    if (access.indexed)
        pointer++;
    const uint32_t least = pointer + 1;
    uint32_t most = least;
    if (!access.stores)
        most++;
    if (args.size() < least || args.size() > most) {
        const bool few = args.size() < least;
        const char *bound = "";
        if (!access.stores && !few)
            bound = "at most ";
        builtin_arity_check(c, loc, few ? least : most, &args, bound);
        return node_error_new(c, loc);
    }
    for (uint32_t &arg : args) {
        arg = conversion_decay(c, arg);
        if (node_is_error(c, arg))
            return arg;
    }
    if (!masked_arguments_check(c, access, args, pointer, loc))
        return node_error_new(c, loc);
    const uint32_t lanes = vector_lanes(c, node_at(c, args[0])->ty);
    const AstQualifiedType lane =
        ast_type_unqualified(type_at(c, node_at(c, args[pointer])->ty)->base);
    AstQualifiedType result = type_basic(AstTypeKind::Void);
    if (!access.stores)
        result = ast_builder_type_ext_vector(c, lane, lanes);
    if (args.size() > least) {
        const AstQualifiedType t = node_at(c, args[least])->ty;
        if (!type_is_vector(c, t) || type_at(c, t)->ext != lanes ||
            !type_is_compatible(c, ast_type_unqualified(type_at(c, t)->base),
                                lane)) {
            report_error(c, node_range(c, args[pointer]).b,
                         "%s argument must be a '%s __attribute__(("
                         "ext_vector_type(%u)))' (vector of %u '%s' values)",
                         masked_ordinal(least), tyname(c, lane), lanes, lanes,
                         tyname(c, lane));
            return node_error_new(c, loc);
        }
        result = ast_type_unqualified(t);
    } else if (!access.stores) {
        const uint32_t zero = conversion_apply(
            c, node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc), lane);
        id_list_append(&args, conversion_apply(c, zero, result));
    }

    common::OwnedBuffer text;
    common::print(text.get(), "({ ");
    if (access.packed)
        common::print(text.get(), "unsigned __n = 0; ");
    if (!access.stores)
        common::print(text.get(), "__typeof__(__e) __r = __e; ");
    for (uint32_t i = 0; i < lanes; i++) {
        common::print(text.get(), "if (__m[", i, "]) ");
        if (!access.stores)
            common::print(text.get(), "__r[", i, "] = ");
        if (access.packed)
            common::print(text.get(), "__p[__n++]");
        else if (access.indexed)
            common::print(text.get(), "__p[__i[", i, "]]");
        else
            common::print(text.get(), "__p[", i, "]");
        if (access.stores)
            common::print(text.get(), " = __v[", i, "]");
        common::print(text.get(), "; ");
    }
    common::print(text.get(), access.stores ? "})" : "__r; })");

    std::array<BodyArgument, 4> bound = {};
    for (uint32_t i = 0; i < args.size(); i++) {
        const char *name = "__v";
        if (i == 0)
            name = "__m";
        else if (i == pointer)
            name = "__p";
        else if (i > pointer)
            name = "__e";
        else if (i == 1 && access.indexed)
            name = "__i";
        bound[i] = {.name = name, .value = args[i], .is_operand = true};
    }
    return body_call_build(
        c, text.data(), common::vspan(bound.data(), args.size()), result, loc);
}

} // namespace cc

} // extern "C++"
