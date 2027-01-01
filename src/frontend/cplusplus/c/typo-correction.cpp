/* vcc front end: "did you mean" for undeclared identifiers and keywords (clang's typo correction) */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "frontend/spelling.h"
#include "common/literal.h"
#include "port/stack-guard.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* keywords clang offers as corrections (Sema's CTypeSpecs) where a type may stand,
   and at the start of a statement the statement keywords too */
static constexpr auto typo_keywords_type = std::to_array<uint16_t>({
    KW_char,    KW_const,    KW_double,   KW_enum,   KW_float,  KW_int,
    KW_long,    KW_short,    KW_signed,   KW_struct, KW_union,  KW_unsigned,
    KW_void,    KW_volatile, KW__Complex, KW_extern, KW_inline, KW_static,
    KW_typedef, KW_restrict, KW__Bool,    KW_bool,
});
static constexpr auto typo_keywords_statement = std::to_array<uint16_t>({
    KW_return,
    KW_goto,
    KW_else,
    KW_if,
    KW_for,
    KW_while,
    KW_do,
    KW_switch,
    KW_break,
    KW_continue,
    KW_case,
    KW_default,
});

static bool typo_keyword_is_offered(Context *c, uint16_t k)
{
    if (!keyword_map[k]) /* bool before C23 */
        return false;
    if (k == KW_break)
        return c->in_loop || c->in_switch;
    if (k == KW_continue)
        return c->in_loop;
    if (k == KW_case || k == KW_default)
        return c->in_switch;
    return true;
}

/* what an undeclared name can have been meant for */
enum class TypoOf : uint8_t { Value, Type, Function };

static bool typo_symbol_fits(const Sym &y, TypoOf wanted)
{
    if (wanted == TypoOf::Function)
        return y.kind == AstSymbolKind::Function;
    return y.kind != AstSymbolKind::Builtin &&
           (y.kind == AstSymbolKind::Typedef) == (wanted == TypoOf::Type);
}

/* the visible symbol id is a typo of (frontend::SpellingSearch), of those that
   fit `wanted`, or with kws (KWS_*) a keyword closer than any
   symbol (*kw).  Returns the symbol, 0 if none */
static uint32_t typo_symbol_find(Context *c, uint32_t id, TypoOf wanted,
                                 int kws, uint32_t *kw)
{
    uint32_t pick = 0, kpick = 0;

    if (kw)
        *kw = 0;
    if (!c->spelling_limit.takes_one())
        return 0;
    frontend::SpellingSearch search(identifier_text(id));
    for (uint32_t i = 1; i < c->nsym; i++) {
        const Sym *y = &c->syms[i];

        if (!y->name || y->name == id || !typo_symbol_fits(*y, wanted))
            continue;
        std::string_view name = identifier_text(y->name);
        if (search.is_close(name) && symbol_lookup(c, y->name) == i &&
            search.offer(name))
            pick = i;
    }
    for (int l = 0; kws && l < 2; l++) {
        const uint16_t *v =
            l ? typo_keywords_statement.data() : typo_keywords_type.data();
        size_t nv = l ? std::size(typo_keywords_statement)
                      : std::size(typo_keywords_type);

        if (l && !(kws & CcTypoKeywordsStatement))
            break;
        for (auto entry : common::vspan(v, nv)) {
            if (!typo_keyword_is_offered(c, entry))
                continue;
            std::string_view name = identifier_text(entry);
            if (search.is_close_keyword(name) && search.offer(name))
                kpick = entry, pick = 0;
        }
    }
    if (search.correction().empty())
        pick = kpick = 0;
    if (kw)
        *kw = kpick;
    return pick;
}

/* the keyword id is a typo of at the start of a statement (CC_TYPO_KEYWORDS_STATEMENT) or where a type
   may stand (CC_TYPO_KEYWORDS_TYPE), if a keyword is its best correction; 0 if not */
uint32_t typo_keyword_find(Context *c, uint32_t id, int kws)
{
    uint32_t kw = 0;

    if (tok(c)->flags & pp::PpTokenFlagFromMacro)
        return 0;
    typo_symbol_find(c, id,
                     kws == CcTypoKeywordsType ? TypoOf::Type : TypoOf::Value,
                     kws, &kw);
    return kw;
}

/* id is a keyword in C23 (or in the GNU modes) but not in this -std: what to use instead */
static const char *typo_c23_word(Context *c, uint32_t id)
{
    struct Row {
        const char *w, *h;
    };
    static constexpr auto t = std::to_array<Row>({
        {.w = "alignas",
         .h = "'alignas' is a keyword in C23: before it, use '_Alignas' "
              "or include <stdalign.h>"},
        {.w = "alignof",
         .h = "'alignof' is a keyword in C23: before it, use '_Alignof' "
              "or include <stdalign.h>"},
        {.w = "bool",
         .h = "'bool' is a keyword in C23: before it, use '_Bool' or "
              "include <stdbool.h>"},
        {.w = "constexpr",
         .h = "'constexpr' is a keyword in C23 (-std=c23): before it, "
              "use 'static const' or an enum constant"},
        {.w = "false",
         .h = "'false' is a keyword in C23: before it, include <stdbool.h>"},
        {.w = "nullptr",
         .h = "'nullptr' is a keyword in C23 (-std=c23): before it, use "
              "NULL from <stddef.h>"},
        {.w = "static_assert",
         .h = "'static_assert' is a keyword in C23: before it, use "
              "'_Static_assert' or include <assert.h>"},
        {.w = "thread_local",
         .h = "'thread_local' is a keyword in C23: before it, use "
              "'_Thread_local' or include <threads.h>"},
        {.w = "true",
         .h = "'true' is a keyword in C23: before it, include <stdbool.h>"},
        {.w = "typeof",
         .h = "'typeof' is a keyword in C23 and the GNU modes "
              "(-std=gnu17): in ISO C17, use '__typeof__'"},
        {.w = "typeof_unqual",
         .h = "'typeof_unqual' is a keyword in C23: before it, use "
              "'__typeof_unqual__'"},
    });
    int m = 0;

    if (c->o->std >= 23)
        return {};
    const char *n = identifier_name(id, &m);
    for (auto entry : t)
        if (static_cast<int>(strlen(entry.w)) == m &&
            !memcmp(entry.w, n, static_cast<size_t>(m)))
            return entry.h;
    return {};
}

void typo_c23_word_help(Context *c, diag::Record *d, uint32_t id)
{
    const char *h = typo_c23_word(c, id);

    if (h)
        diag::record_help_set(pp::diagnostics(c->p), d, "%s", h);
}

/* after the error of a call to id, which nothing declares: the function that it
   is a typo of (clang: of any type) */
void typo_function_note(Context *c, uint32_t id, uint32_t loc)
{
    uint32_t s = typo_symbol_find(c, id, TypoOf::Function, 0, {});
    if (!s)
        return;
    int m = 0;
    const char *text = identifier_name(c->syms[s].name, &m);
    /* (a fix-it's text ends in a NUL) */
    char *name =
        static_cast<char *>(heap_allocate(c, static_cast<size_t>(m) + 1));
    memcpy(name, text, static_cast<size_t>(m)), name[m] = 0;
    diag::Span r = {.b = loc, .e = pp::token_end_find(c->p, loc)};
    diag::Fixit fx =
        VCC_LITERAL(diag::Fixit, r.b, r.e, name, diag::ApplicabilityMaybe);
    report(c, "note", loc, common::vspan(&r, 1), common::vspan(&fx, 1),
           "did you mean '%s'?", name);
    report_note(c, c->syms[s].loc, "'%s' declared here", name);
}

/* "<msg> 'id'; did you mean 'x'?" with the fix-it and the "declared here" note,
   or just "<msg> 'id'"; returns the correction, a symbol or with kws (KWS_*) and kw
   a keyword in *kw */
uint32_t undeclared_report(Context *c, const char *msg, uint32_t id,
                           uint32_t loc, bool types, int kws, uint32_t *kw)
{
    /* clang does not correct a name from a macro expansion (and says where it was spelled) */
    bool mac = (tok(c)->loc == loc ? tok(c)->flags : c->previous.flags) &
               pp::PpTokenFlagFromMacro;
    uint32_t k = 0, s = mac ? 0
                            : typo_symbol_find(
                                  c, id, types ? TypoOf::Type : TypoOf::Value,
                                  kw ? kws : 0, &k);
    diag::Span r = {.b = loc, .e = pp::token_end_find(c->p, loc)};
    bool tn =
        msg[1] ==
        'n'; /* "unknown type name", else "use of undeclared identifier" */

    if (kw)
        *kw = k;
    if (mac) {
        int m = 0;
        const char *t = identifier_name(id, &m);
        diag::Info d = {.what = "error",
                        .loc = loc,
                        .r = common::vspan(&r, 1),
                        .macro_token = {t, static_cast<uint32_t>(m)}};

        report_error_limit(c), c->errors++, c->ndiag++;
        diag::report_extended(pp::diagnostics(c->p), &d,
                              tn ? "unknown type name '%.*s'"
                                 : "use of undeclared identifier '%.*s'",
                              identifier_length(id), identifier_string(id));
        return 0;
    }

    if (s || k) {
        int m = 0;
        const char *t = identifier_name(s ? c->syms[s].name : k, &m);
        char *fs =
            static_cast<char *>(heap_allocate(c, static_cast<size_t>(m) + 1));

        memcpy(fs, t, static_cast<size_t>(m)), fs[m] = 0;
        diag::Fixit fx =
            VCC_LITERAL(diag::Fixit, r.b, r.e, fs, diag::ApplicabilityMaybe);
        report(c, "error", loc, common::vspan(&r, 1), common::vspan(&fx, 1),
               tn ? "unknown type name '%.*s'; did you mean '%s'?"
                  : "use of undeclared identifier '%.*s'; did you mean '%s'?",
               identifier_length(id), identifier_string(id), fs);
        if (s)
            report_note(c, c->syms[s].loc, "'%s' declared here", fs);
    } else {
        /* clang: a caret alone under an unknown type name, a range under an undeclared identifier */
        const char *h = library_header(c, id), *w = typo_c23_word(c, id);

        if (h || w) {

            report_error_limit(c), c->errors++, c->ndiag++;
            diag::Record *d = diag::record_begin(
                pp::diagnostics(c->p), diag::LevelError, loc,
                tn ? "unknown type name '%.*s'"
                   : "use of undeclared identifier '%.*s'",
                identifier_length(id), identifier_string(id));
            if (!tn)
                diag::record_label_add(pp::diagnostics(c->p), d, r.b, r.e);
            if (w)
                diag::record_help_set(pp::diagnostics(c->p), d, "%s", w);
            else
                diag::record_help_set(
                    pp::diagnostics(c->p), d, "'%.*s' is declared in <%s>",
                    identifier_length(id), identifier_string(id), h);
            if (h)
                library_include_fixit(c, d, loc, h);
            diag::record_emit(pp::diagnostics(c->p), d);
        } else
            report(c, "error", loc, common::vspan(&r, tn ? 0 : 1), {},
                   tn ? "unknown type name '%.*s'"
                      : "use of undeclared identifier '%.*s'",
                   identifier_length(id), identifier_string(id));
    }
    return s;
}

bool token_is_typedef_name(Context *c, const pp::Ptok *t)
{
    if (t->kind != lex::LexTokenIdentifier || token_keyword(t))
        return false;
    return symbol_is_typedef_identifier(c, t->id);
}

} // namespace cc

} // extern "C++"
