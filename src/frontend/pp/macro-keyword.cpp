/* vcc preprocessor: -Wkeyword-macro (-pedantic), a C++ keyword defined as a
   macro */
#include <algorithm>
#include <array>
#include <string_view>

#include "common/attributes.h"
#include "pp-internal.h"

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
constexpr auto CXX_KEYWORDS = std::to_array<CxxKeyword>({
    {"alignas", 11},
    {"alignof", 11},
    {"asm", 98},
    {"auto", 98},
    {"bool", 98},
    {"break", 98},
    {"case", 98},
    {"catch", 98},
    {"char", 98},
    {"char16_t", 11},
    {"char32_t", 11},
    {"char8_t", 20},
    {"class", 98},
    {"co_await", 20},
    {"co_return", 20},
    {"co_yield", 20},
    {"concept", 20},
    {"const", 98},
    {"const_cast", 98},
    {"consteval", 20},
    {"constexpr", 11},
    {"constinit", 20},
    {"continue", 98},
    {"decltype", 11},
    {"default", 98},
    {"delete", 98},
    {"do", 98},
    {"double", 98},
    {"dynamic_cast", 98},
    {"else", 98},
    {"enum", 98},
    {"explicit", 98},
    {"export", 98},
    {"extern", 98},
    {"false", 98},
    {"final", 11},
    {"float", 98},
    {"for", 98},
    {"friend", 98},
    {"goto", 98},
    {"if", 98},
    {"inline", 98},
    {"int", 98},
    {"long", 98},
    {"mutable", 98},
    {"namespace", 98},
    {"new", 98},
    {"noexcept", 11},
    {"nullptr", 11},
    {"operator", 98},
    {"override", 11},
    {"private", 98},
    {"protected", 98},
    {"public", 98},
    {"register", 98},
    {"reinterpret_cast", 98},
    {"requires", 20},
    {"return", 98},
    {"short", 98},
    {"signed", 98},
    {"sizeof", 98},
    {"static", 98},
    {"static_assert", 11},
    {"static_cast", 98},
    {"struct", 98},
    {"switch", 98},
    {"template", 98},
    {"this", 98},
    {"thread_local", 11},
    {"throw", 98},
    {"true", 98},
    {"try", 98},
    {"typedef", 98},
    {"typeid", 98},
    {"typename", 98},
    {"union", 98},
    {"unsigned", 98},
    {"using", 98},
    {"virtual", 98},
    {"void", 98},
    {"volatile", 98},
    {"wchar_t", 98},
    {"while", 98},
});
static_assert(std::ranges::is_sorted(CXX_KEYWORDS, {}, &CxxKeyword::name));

constexpr int CXX_LATEST = 26;

std::string_view name_of(uint32_t id)
{
    return {common::intern_ents[id].s, common::intern_ents[id].len};
}

/* whether `name` is a keyword of the edition of year `year` */
bool is_keyword(std::string_view name, int year)
{
    const auto *k =
        std::ranges::lower_bound(CXX_KEYWORDS, name, {}, &CxxKeyword::name);
    if (k == CXX_KEYWORDS.end() || k->name != name)
        return false;
    return k->since == 98 || (year < 98 && year >= k->since);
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

VPRIV VNOINLINE VCOLD void macro_keyword_warn(pp::Context *p,
                                              const pp::Macro *m, uint32_t loc)
{
    std::string_view name = name_of(m->name);
    if (!is_keyword(name, p->options->cxx) || is_configuration(m, name))
        return;
    static constexpr const char *const g[] = {"pedantic", nullptr};
    pp::DiagInfo d = {.what = "warning",
                      .loc = loc,
                      .r = nullptr,
                      .nr = 0,
                      .fx = nullptr,
                      .nfx = 0,
                      .ms = nullptr,
                      .mlen = 0};
    if (pp::diag_warning_report(p, "keyword-macro", false, g, &d,
                                "keyword is hidden by macro definition"))
        PP_HEADER_CACHE_REGION_REJECT(p); /* (a replay would not say it) */
}

} // namespace pp
