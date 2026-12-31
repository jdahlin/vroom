/*
 * builtin-definitions.cpp: [impl.clang] the builtins that both languages have
 * as text (frontend/builtin-bodies.h), as functions a translation unit
 * declares.  A unit that names one is given its function behind its last
 * token, and the analysis reads that first (analyse_module_unit).
 */
module;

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
                   common::Buffer *out)
{
    const frontend::CxxDeclaration &declared = row.cxx;
    if (*declared.template_head)
        common::print(out, "template <", declared.template_head, ">\n");
    common::print(out,
                  "static __inline__ __attribute__((__always_inline__, "
                  "__nothrow__)) ",
                  declared.returns, " ", row.spelling, "(", declared.parameters,
                  ")\n{\n");
    if (*declared.check)
        common::print(out, "_Static_assert(", declared.check, ");\n");
    common::print(out, "return ", body, ";\n}\n");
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
        const frontend::BodyBinding &row = frontend::body_bindings[k];
        const std::string_view name = row.spelling;
        if (builtins_given[k] || !body_of(row, files.behavior) ||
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
        const frontend::BodyBinding &row = frontend::body_bindings[asked.row];
        if (builtins_given[asked.row])
            define(row, *body_of(row, files.behavior), text.get());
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
