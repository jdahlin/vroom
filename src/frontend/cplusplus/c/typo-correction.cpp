/* vcc front end: "did you mean" for undeclared identifiers and keywords (clang's typo correction) */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "frontend/edit-distance.h"
#include "common/literal.h"
#include "port/stack-guard.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* keywords clang offers as corrections (Sema's CTypeSpecs) where a type may stand,
   and at the start of a statement the statement keywords too */
static constexpr uint16_t typo_keywords_type[] = {
    KW_char,    KW_const,    KW_double,   KW_enum,   KW_float,  KW_int,
    KW_long,    KW_short,    KW_signed,   KW_struct, KW_union,  KW_unsigned,
    KW_void,    KW_volatile, KW__Complex, KW_extern, KW_inline, KW_static,
    KW_typedef, KW_restrict, KW__Bool,    KW_bool,
};
static constexpr uint16_t typo_keywords_statement[] = {
    KW_return, KW_goto,   KW_else,  KW_if,       KW_for,  KW_while,
    KW_do,     KW_switch, KW_break, KW_continue, KW_case, KW_default,
};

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

/* clang's typo correction: the visible symbol closest to id (edit distance at most
   (len + 2) / 3), of a type name (types) or of anything else, or with kws (KWS_*)
   a keyword closer than any symbol (*kw); rejected, as clang does, when the name is
   under three times as long as the distance.  Returns the symbol, 0 if none */
static uint32_t typo_symbol_find(Context *c, uint32_t id, bool types, int kws,
                                 uint32_t *kw)
{
    int n = 0, max = 0, best = 0;
    const char *s = identifier_name(id, &n);
    uint32_t pick = 0, kpick = 0;
    int lim = pp::option_spell_limit(c->p);

    if (kw)
        *kw = 0;
    /* clang tries 50 corrections per TU (failed ones count): each scans every symbol */
    if (lim == -2 ||
        (lim != -1 && c->ntypo++ >= static_cast<uint32_t>(lim ? lim : 50)))
        return 0;
    max = best = (n + 2) / 3;
    for (uint32_t i = 1; i < c->nsym; i++) {
        const Sym *y = &c->syms[i];
        int m = 0, d = 0;
        const char *t = nullptr;

        if (!y->name || y->name == id ||
            (y->kind == AstSymbolTypedef) != types ||
            y->kind == AstSymbolBuiltin)
            continue;
        t = identifier_name(y->name, &m);
        if (m > 1 && t[0] == '_' &&
            (t[1] == '_' || (t[1] >= 'A' && t[1] <= 'Z')))
            continue;
        if (symbol_lookup(c, y->name) != i)
            continue;
        d = frontend::edit_distance({s, static_cast<size_t>(n)},
                                    {t, static_cast<size_t>(m)}, max);
        if (d <= max && (!pick || d < best))
            pick = i, best = d;
    }
    for (int l = 0; kws && l < 2; l++) {
        const uint16_t *v = nullptr;
        if (l) {
            v = typo_keywords_statement;
        } else {
            v = typo_keywords_type;
        }
        size_t nv = 0;
        if (l) {
            nv = std::size(typo_keywords_statement);
        } else {
            nv = std::size(typo_keywords_type);
        }

        if (l && !(kws & CcTypoKeywordsStatement))
            break;
        for (auto entry : common::vspan(v, nv)) {
            int m = 0, d = 0;
            const char *t = nullptr;

            if (!typo_keyword_is_offered(c, entry))
                continue;
            t = identifier_name(entry, &m);
            d = frontend::edit_distance({s, static_cast<size_t>(n)},
                                        {t, static_cast<size_t>(m)}, max);
            if (d <= max && (!(pick || kpick) || d < best))
                kpick = entry, pick = 0, best = d;
        }
    }
    if ((pick || kpick) && best > 0 && n / best < 3)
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
    typo_symbol_find(c, id, kws == CcTypoKeywordsType, kws, &kw);
    return kw;
}

/* id is a keyword in C23 (or in the GNU modes) but not in this -std: what to use instead */
static const char *typo_c23_word(Context *c, uint32_t id)
{
    static const struct {
        const char *w, *h;
    } t[] = {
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
    };
    int m = 0;
    const char *n = nullptr;

    if (c->o->std >= 23)
        return nullptr;
    n = identifier_name(id, &m);
    for (auto entry : t)
        if (static_cast<int>(strlen(entry.w)) == m &&
            !memcmp(entry.w, n, static_cast<size_t>(m)))
            return entry.h;
    return nullptr;
}

void typo_c23_word_help(Context *c, diag::Record *d, uint32_t id)
{
    const char *h = typo_c23_word(c, id);

    if (h)
        diag::record_help_set(pp::diagnostics(c->p), d, "%s", h);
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
    uint32_t k = 0,
             s = mac ? 0 : typo_symbol_find(c, id, types, kw ? kws : 0, &k);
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
                        .r = &r,
                        .nr = 1,
                        .fx = nullptr,
                        .nfx = 0,
                        .ms = t,
                        .mlen = static_cast<uint32_t>(m)};

        report_error_limit(c), c->errors++, c->ndiag++;
        diag::report_extended(pp::diagnostics(c->p), &d,
                              tn ? "unknown type name '%.*s'"
                                 : "use of undeclared identifier '%.*s'",
                              identifier_length(id), identifier_string(id));
        return 0;
    }

    if (s || k) {
        int m = 0;
        uint32_t selected = 0;
        if (s) {
            selected = c->syms[s].name;
        } else {
            selected = k;
        }
        const char *t = identifier_name(selected, &m);
        char *fs =
            static_cast<char *>(heap_allocate(c, static_cast<size_t>(m) + 1));
        diag::Fixit fx{};

        memcpy(fs, t, static_cast<size_t>(m)), fs[m] = 0;
        fx = VCC_LITERAL(diag::Fixit, r.b, r.e, fs, diag::ApplicabilityMaybe);
        report(c, "error", loc, &r, 1, &fx, 1,
               tn ? "unknown type name '%.*s'; did you mean '%s'?"
                  : "use of undeclared identifier '%.*s'; did you mean '%s'?",
               identifier_length(id), identifier_string(id), fs);
        if (s)
            report_note(c, c->syms[s].loc, "'%s' declared here", fs);
    } else {
        /* clang: a caret alone under an unknown type name, a range under an undeclared identifier */
        const char *h = library_header(c, id), *w = typo_c23_word(c, id);

        if (h || w) {
            diag::Record *d = nullptr;

            report_error_limit(c), c->errors++, c->ndiag++;
            d = diag::record_begin(pp::diagnostics(c->p), diag::LevelError, loc,
                                   tn ? "unknown type name '%.*s'"
                                      : "use of undeclared identifier '%.*s'",
                                   identifier_length(id),
                                   identifier_string(id));
            if (!tn)
                diag::record_label_add(pp::diagnostics(c->p), d, r.b, r.e,
                                       nullptr);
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
            report(c, "error", loc, &r, tn ? 0 : 1, nullptr, 0,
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
