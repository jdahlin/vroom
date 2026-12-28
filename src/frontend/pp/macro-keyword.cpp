/* vcc preprocessor: -Wkeyword-macro (-pedantic), a C++ keyword defined as a
   macro */
module;

#include <source_location>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include "common/attributes.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{
namespace
{

struct CxxKeyword {
    std::string_view name;
    int since; /* its standard's year */
};

/* [lex.key], and [lex.name]/2's identifiers with special meaning that clang
   counts among them; sorted */
static constexpr std::array<CxxKeyword, 83> CXX_KEYWORDS = {{
    {.name = "alignas", .since = 11},
    {.name = "alignof", .since = 11},
    {.name = "asm", .since = 98},
    {.name = "auto", .since = 98},
    {.name = "bool", .since = 98},
    {.name = "break", .since = 98},
    {.name = "case", .since = 98},
    {.name = "catch", .since = 98},
    {.name = "char", .since = 98},
    {.name = "char16_t", .since = 11},
    {.name = "char32_t", .since = 11},
    {.name = "char8_t", .since = 20},
    {.name = "class", .since = 98},
    {.name = "co_await", .since = 20},
    {.name = "co_return", .since = 20},
    {.name = "co_yield", .since = 20},
    {.name = "concept", .since = 20},
    {.name = "const", .since = 98},
    {.name = "const_cast", .since = 98},
    {.name = "consteval", .since = 20},
    {.name = "constexpr", .since = 11},
    {.name = "constinit", .since = 20},
    {.name = "continue", .since = 98},
    {.name = "decltype", .since = 11},
    {.name = "default", .since = 98},
    {.name = "delete", .since = 98},
    {.name = "do", .since = 98},
    {.name = "double", .since = 98},
    {.name = "dynamic_cast", .since = 98},
    {.name = "else", .since = 98},
    {.name = "enum", .since = 98},
    {.name = "explicit", .since = 98},
    {.name = "export", .since = 98},
    {.name = "extern", .since = 98},
    {.name = "false", .since = 98},
    {.name = "final", .since = 11},
    {.name = "float", .since = 98},
    {.name = "for", .since = 98},
    {.name = "friend", .since = 98},
    {.name = "goto", .since = 98},
    {.name = "if", .since = 98},
    {.name = "inline", .since = 98},
    {.name = "int", .since = 98},
    {.name = "long", .since = 98},
    {.name = "mutable", .since = 98},
    {.name = "namespace", .since = 98},
    {.name = "new", .since = 98},
    {.name = "noexcept", .since = 11},
    {.name = "nullptr", .since = 11},
    {.name = "operator", .since = 98},
    {.name = "override", .since = 11},
    {.name = "private", .since = 98},
    {.name = "protected", .since = 98},
    {.name = "public", .since = 98},
    {.name = "register", .since = 98},
    {.name = "reinterpret_cast", .since = 98},
    {.name = "requires", .since = 20},
    {.name = "return", .since = 98},
    {.name = "short", .since = 98},
    {.name = "signed", .since = 98},
    {.name = "sizeof", .since = 98},
    {.name = "static", .since = 98},
    {.name = "static_assert", .since = 11},
    {.name = "static_cast", .since = 98},
    {.name = "struct", .since = 98},
    {.name = "switch", .since = 98},
    {.name = "template", .since = 98},
    {.name = "this", .since = 98},
    {.name = "thread_local", .since = 11},
    {.name = "throw", .since = 98},
    {.name = "true", .since = 98},
    {.name = "try", .since = 98},
    {.name = "typedef", .since = 98},
    {.name = "typeid", .since = 98},
    {.name = "typename", .since = 98},
    {.name = "union", .since = 98},
    {.name = "unsigned", .since = 98},
    {.name = "using", .since = 98},
    {.name = "virtual", .since = 98},
    {.name = "void", .since = 98},
    {.name = "volatile", .since = 98},
    {.name = "wchar_t", .since = 98},
    {.name = "while", .since = 98},
}};
static_assert(std::ranges::is_sorted(CXX_KEYWORDS, {}, &CxxKeyword::name));

static constexpr int CXX_LATEST = 26;

std::string_view name_of(uint32_t id)
{
    return {port::intern_ents[id].s, port::intern_ents[id].len};
}

/* whether `name` is a keyword of the edition of year `year` */
bool is_keyword(std::string_view name, int year)
{
    auto at = static_cast<size_t>(
        std::ranges::lower_bound(CXX_KEYWORDS, name, {}, &CxxKeyword::name) -
        CXX_KEYWORDS.begin());
    if (at == CXX_KEYWORDS.size() || CXX_KEYWORDS[at].name != name)
        return false;
    int since = CXX_KEYWORDS[at].since;
    return since == 98 || (year < 98 && year >= since);
}

/* [impl.clang]: `inline` as itself, as a keyword with underscores around it
   (__inline__), or an empty extern, inline, static or const: what a
   configuration does, not warned of */
bool is_configuration(const pp::Macro *m, std::string_view name)
{
    if (!m->body_count)
        return name == "extern" || name == "inline" || name == "static" ||
               name == "const";
    if (m->body_count != 1 || m->body[0].kind != lex::LexTokenIdentifier)
        return false;
    std::string_view value(m->source + m->body[0].off, m->body[0].len);
    if (value.starts_with("__")) {
        value.remove_prefix(2);
        if (value.ends_with("__"))
            value.remove_suffix(2);
    } else if (value.starts_with("_")) {
        value.remove_prefix(1);
    }
    /* (clang compares the tokens' kinds: any identifier for these two, which
       are identifiers) */
    if ((name == "final" || name == "override") &&
        !is_keyword(value, CXX_LATEST))
        return true;
    return value == name;
}

} // namespace

VNOINLINE VCOLD void macro_keyword_warn(pp::Context *p, const pp::Macro *m,
                                        uint32_t loc)
{
    std::string_view name = name_of(m->name);
    if (!is_keyword(name, p->options->cxx) || is_configuration(m, name))
        return;
    static constexpr std::array<const char *, 2> groups = {"pedantic", nullptr};
    diag::Info d = {.what = "warning",
                    .loc = loc,
                    .r = nullptr,
                    .nr = 0,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = nullptr,
                    .mlen = 0};
    if (diag::warning_report(&p->diagnostics, "keyword-macro", false,
                             groups.data(), &d,
                             "keyword is hidden by macro definition"))
        pp::header_cache_region_reject(p); /* (a replay would not say it) */
}

} // namespace pp

} // extern "C++"
