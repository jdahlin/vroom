/*
 * builtin-definitions.cpp: [impl.clang] the builtins that both languages have
 * as text (frontend/builtin-bodies.h, lane-builtins.h), as functions a translation unit
 * declares.  A unit that names one is given its function behind its last
 * token, and the analysis reads that first (analyse_module_unit).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* the function's body for the target; none: the builtin is of another one */
static Optional<const char *>
body_of(const frontend::BodyBinding &row,
        const ImplementationDefinedBehavior &behavior)
{
    if (!*row.cxx.returns)
        return none_value;
    if (!row.arm64 || behavior.x86_64)
        return row.text;
    if (behavior.wasm || !*row.arm64)
        return none_value;
    return row.arm64;
}

static void define(const frontend::BodyBinding &row, const char *body,
                   const ImplementationDefinedBehavior &behavior,
                   common::Buffer *out)
{
    const frontend::CxxDeclaration &declared = row.cxx;
    if (*declared.template_head)
        common::print(out, "template <", declared.template_head, ">\n");
    if (declared.constant && behavior.edition >= StandardEdition::Cplusplus11)
        common::print(out, "constexpr ");
    common::print(out,
                  "static __inline__ __attribute__((__always_inline__, "
                  "__nothrow__)) ",
                  declared.returns, " ", row.spelling, "(", declared.parameters,
                  ")\n{\n");
    if (*declared.check)
        common::print(out, "_Static_assert(", declared.check, ");\n");
    common::print(out, "return ", body, ";\n}\n");
}

/* a type of a lane, and what its text has of it */
struct LaneType {
    const char *spelling;
    const char *part; /* the integer's unsigned type or the suffix */
};
static constexpr auto lane_integers = std::to_array<LaneType>({
    {.spelling = "char", .part = "unsigned char"},
    {.spelling = "signed char", .part = "unsigned char"},
    {.spelling = "unsigned char", .part = "unsigned char"},
    {.spelling = "short", .part = "unsigned short"},
    {.spelling = "unsigned short", .part = "unsigned short"},
    {.spelling = "int", .part = "unsigned"},
    {.spelling = "unsigned", .part = "unsigned"},
    {.spelling = "long", .part = "unsigned long"},
    {.spelling = "unsigned long", .part = "unsigned long"},
    {.spelling = "long long", .part = "unsigned long long"},
    {.spelling = "unsigned long long", .part = "unsigned long long"},
});
static constexpr auto lane_floats = std::to_array<LaneType>({
    {.spelling = "float", .part = "f"},
    {.spelling = "double", .part = ""},
    {.spelling = "long double", .part = "l"},
    {.spelling = "_Float16", .part = "f"},
    {.spelling = "__float128", .part = "f128"},
});

/* the head of a lane builtin's function up to its body: of `second` a type
   of its own for the second parameter, if it has one */
static void lane_function(const frontend::LaneBuiltin &row,
                          const char *specifier, const char *returns,
                          const char *type, const char *second,
                          common::Buffer *out)
{
    common::print(out, specifier,
                  "static __inline__ __attribute__((__always_inline__, "
                  "__nothrow__)) ",
                  returns, " ", row.name, "(", type, " __a");
    if (row.most > 1)
        common::print(out, ", ", second, " __b");
    if (row.most > 1 && row.most != row.least)
        common::print(out, " = ", row.none);
    common::print(out, ")\n{\n");
}

/* a function of each type of a lane, and of a vector one that calls it for
   each; of a reduction only the vector's */
static void define(const frontend::LaneBuiltin &row,
                   const ImplementationDefinedBehavior &behavior,
                   common::Buffer *out)
{
    using Form = frontend::LaneForm;
    const bool integer = row.operand == frontend::LaneOperand::Integer;
    /* [dcl.constexpr]/3: with loops since C++14 */
    const char *specifier = "";
    if (integer && behavior.edition >= StandardEdition::Cplusplus14)
        specifier = "constexpr ";
    if (row.form != Form::Each) {
        common::print(out, "template <class __V>\n");
        constexpr const char *lane = "__typeof__((*(__V *)0)[0])";
        lane_function(row, specifier, lane, "__V", lane, out);
        if (row.form == Form::Smallest)
            common::print(out, "__typeof__(__a[0]) __b, __r = __a[0];\n"
                               "for (int __i = 1; ");
        else
            common::print(out, "__typeof__(__a[0]) __r = __b;\n"
                               "for (int __i = 0; ");
        common::print(out, "__i < (int)__builtin_vectorelements(__V); __i++)");
        if (row.form == Form::Smallest)
            common::print(out, " {\n__b = __a[__i];\n__r = ");
        else
            common::print(out, " {\n__r = __r");
        frontend::lane_append(out, row.lane, {}, "__r", "__b", "");
        if (row.form == Form::Sum)
            common::print(out, "__a[__i]");
        common::print(out, ";\n}\nreturn __r;\n}\n");
        return;
    }
    CheckedSpan<const LaneType> types{lane_floats.data(), lane_floats.size()};
    if (integer)
        types = {lane_integers.data(), lane_integers.size()};
    const bool scales = row.name == frontend::lane_scale;
    for (const LaneType &type : types) {
        const std::string_view spelling = type.spelling;
        if ((spelling == "_Float16" && behavior.wasm) ||
            (spelling == "__float128" && !behavior.has_float128()))
            continue;
        const char *second = type.spelling;
        if (scales)
            second = "int";
        lane_function(row, specifier, type.spelling, type.spelling, second,
                      out);
        common::print(out, "return (", type.spelling, ")(");
        frontend::lane_append(out, row.lane,
                              {.unsigned_type = type.part,
                               .suffix = type.part,
                               .bits = "(int)(sizeof(__a) * 8)"},
                              "__a", "__b", "");
        common::print(out, ");\n}\n");
    }
    const char *second = "__V";
    common::print(out, "template <class __V");
    if (scales) {
        common::print(out, ", class __W");
        second = "__W";
    }
    common::print(out, ">\n");
    /* (a vector alone has lanes: a scalar's exponent of another type is
       converted by the functions above) */
    const char *returns = "__V";
    if (scales)
        returns = "__typeof__((void)(*(__V *)0)[0], *(__V *)0)";
    lane_function(row, specifier, returns, "__V", second, out);
    common::print(out,
                  "__V __r = __V();\n"
                  "for (int __i = 0; "
                  "__i < (int)__builtin_vectorelements(__V); __i++)\n"
                  "__r[__i] = ",
                  row.name, "(__a[__i]");
    if (row.most > 1)
        common::print(out, ", __b[__i]");
    common::print(out, ");\nreturn __r;\n}\n");
}

/* the builtins of both tables, those of lanes behind the others */
static constexpr size_t bodies = frontend::body_bindings.size();

constexpr const char *function_name(size_t builtin)
{
    if (builtin < bodies)
        return frontend::body_bindings[builtin].spelling;
    return frontend::lane_builtins[builtin - bodies].name;
}

/* a name with zeros behind it: interning reads up to 16 bytes from its start
   and up to 7 behind its end (port/intern.h) */
struct PaddedName {
    std::array<char, 64> text;
    size_t length;
};

static constexpr auto padded_names = [] {
    std::array<PaddedName, bodies + frontend::lane_builtins.size()> names{};
    for (size_t k = 0; k < names.size(); k++) {
        const std::string_view name = function_name(k);
        /* (one without room for the zeros does not compile) */
        names[k].text.at(name.size() + 7) = 0;
        for (size_t i = 0; i < name.size(); i++)
            names[k].text[i] = name[i];
        names[k].length = name.size();
    }
    return names;
}();

static bool is_defined(size_t builtin,
                       const ImplementationDefinedBehavior &behavior)
{
    if (builtin < bodies)
        return body_of(frontend::body_bindings[builtin], behavior).has_value();
    return !frontend::lane_builtins[builtin - bodies].direct;
}

bool TokenStream::enter_builtins(TokenIndex at)
{
    /* (an imported unit's end, not the source's) */
    if (!complete || at.index() + 1 < tokens.size())
        return false;
    /* OPTIMIZATION: a name no file has spelled is asked of no token */
    struct Named {
        uint32_t identifier;
        size_t row;
    };
    OwnedArray<Named> spelled;
    for (size_t k = 0; k < builtins_given.size(); k++) {
        const std::string_view name{padded_names[k].text.data(),
                                    padded_names[k].length};
        if (builtins_given[k] || !is_defined(k, files.behavior) ||
            !port::intern_find(name.data(), name.size(),
                               port::intern_hash(name.data(), name.size())))
            continue;
        spelled.append(
            {.identifier =
                 files.identifiers.intern(name.data(), name.size()) + 1,
             .row = k});
    }
    if (spelled.empty())
        return false;
    for (uint32_t i = 0; i < tokens.size(); i++) {
        if (tokens[TokenIndex{i}].kind != TokenKind::Identifier)
            continue;
        const uint32_t identifier = this->identifier(TokenIndex{i});
        for (const Named &asked : spelled)
            if (asked.identifier == identifier)
                builtins_given[asked.row] = true;
    }
    OwnedBuffer text;
    for (const Named &asked : spelled) {
        if (!builtins_given[asked.row])
            continue;
        if (asked.row >= bodies) {
            define(frontend::lane_builtins[asked.row - bodies], files.behavior,
                   text.get());
            continue;
        }
        const frontend::BodyBinding &row = frontend::body_bindings[asked.row];
        define(row, *body_of(row, files.behavior), files.behavior, text.get());
    }
    if (!text.size())
        return false;
    pp::builtin_text_enter(&*c_source, text.data(), text.size());
    resume();
    builtins_first = TokenIndex{tokens.size()};
    return true;
}

void TokenStream::leave_builtins()
{
    builtins_end = TokenIndex{(tokens.size() - 1)};
    pp::module_text_leave(&*c_source);
}

void Parser::declarations_to_end()
{
    while (!at_end())
        declaration();
    if (!tokens.enter_builtins(position))
        return;
    while (!at_end())
        declaration();
    tokens.leave_builtins();
}

} // namespace cplusplus

} // extern "C++"
