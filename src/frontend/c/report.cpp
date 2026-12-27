/* vcc front end: diagnostics in clang's format, the report entries and their flags */
#include <array>
#include "common/attributes.h"
#include "cc-internal.h"
#include "common/span.h"
#include "port/cpu.h"
#include "common/fail.h"

namespace cc
{

/* ---------------- diagnostics ---------------- */

/* Clang's implicit limit permits 19 errors plus the fatal record; an explicit
 * -ferror-limit=AST_NODE permits AST_NODE errors before the fatal (0 means unlimited). */
CC_PRIVATE void report_error_limit(cc::Context *c)
{
    int lim = pp::option_error_limit(c->p);

    if (!lim)
        lim = 19;
    if (lim > 0 && pp::error_count(c->p) >= lim) {
        diag::Info d = {.what = "fatal error",
                        .loc = UINT32_MAX,
                        .r = nullptr,
                        .nr = 0,
                        .fx = nullptr,
                        .nfx = 0,
                        .ms = nullptr,
                        .mlen = 0};

        diag::report_extended(
            pp::diagnostics(c->p), &d,
            "too many errors emitted, stopping now [-ferror-limit=]");
        longjmp(c->bail, 1);
    }
}

CC_PRIVATE void diag(cc::Context *c, uint32_t loc, const char *what,
                     const char *fmt, va_list ap)
{
    c->ndiag++;
    int level = 0;
    if (what[0] == 'e') {
        level = diag::LevelError;
    } else if (what[0] == 'w') {
        level = diag::LevelWarning;
    } else {
        level = diag::LevelNote;
    }
    diag::record_emit(
        pp::diagnostics(c->p),
        diag::record_begin_va(pp::diagnostics(c->p), level, loc, fmt, ap));
}

/* -Winvalid-pp-token for the unknown tokens read ahead (they always end in an error: here, not per token) */
static void report_unknown_tokens(cc::Context *c)
{
    for (const auto &entry : common::vspan(c->tk, c->ntk)) {
        const pp::Ptok *t = &entry;

        if (t->kind == lex::LexTokenUnknown &&
            !(t->flags & pp::PpTokenFlagFromMacro) && t->loc != c->unk_loc) {
            c->unk_loc = t->loc;
            pp::token_invalid_report(c->p, t->s, t->len, t->loc);
        }
    }
}

VFORMAT(3, 4)
CC_PRIVATE void report_error(cc::Context *c, uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    cc::report_unknown_tokens(c);
    cc::report_error_limit(c);
    va_start(ap, fmt);
    cc::diag(c, loc, "error", fmt, ap);
    va_end(ap);
    c->errors++;
}

VFORMAT(3, 4)
VNORETURN CC_PRIVATE void report_fatal(cc::Context *c, uint32_t loc,
                                       const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    cc::report_unknown_tokens(c);
    cc::report_error_limit(c);
    va_start(ap, fmt);
    cc::diag(c, loc, "error", fmt, ap);
    va_end(ap);
    c->errors++;
    cc::recovery_jump(c);
}

/* a record with clang's ranges and fix-its */
/* c->dms to the record (pp moves the location to the macro invocation and adds the
   "expanded from macro" notes at the body token so spelled) */
static void report_macro_notes_take(cc::Context *c, diag::Record *d)
{
    if (c->dms != nullptr) [[unlikely]] {
        if (*c->dms)
            diag::record_macro_set(d, c->dms,
                                   static_cast<uint32_t>(strlen(c->dms)));
        c->dms = nullptr;
    }
    if (c->dfx.s != nullptr) [[unlikely]] {
        diag::record_fixit_add(pp::diagnostics(c->p), d, c->dfx.b, c->dfx.e,
                               c->dfx.s, diag::ApplicabilityMachine);
        c->dfx.s = nullptr;
    }
}

/* the spelling of punctuator kind k ("" for others) */
CC_PRIVATE const char *punctuator_spelling(int k)
{
    static const auto s = std::to_array<const char *const>({
        "[",   "]", "(",  ")",  "{",   "}",  ".",  "...", "&",  "&&",
        "&=",  "*", "*=", "+",  "++",  "+=", "-",  "->",  "--", "-=",
        "~",   "!", "!=", "/",  "/=",  "%",  "%=", "<",   "<<", "<=",
        "<<=", ">", ">>", ">=", ">>=", "^",  "^=", "|",   "||", "|=",
        "?",   ":", "::", ";",  "=",   "==", ",",  "#",   "##",
    });
    static_assert(std::size(s) ==
                      lex::LexTokenKindCount - lex::LexTokenLeftSquare,
                  "punctuators");
    if (k >= lex::LexTokenLeftSquare && k < lex::LexTokenKindCount) {
        return s[static_cast<size_t>(k - lex::LexTokenLeftSquare)];
    }
    return "";
}

static diag::Record *rec(cc::Context *c, int level, uint32_t loc,
                         const diag::Span *r, int nr, const diag::Fixit *fx,
                         int nfx, const char *fmt, va_list ap)
{
    diag::Record *d =
        diag::record_begin_va(pp::diagnostics(c->p), level, loc, fmt, ap);

    cc::report_macro_notes_take(c, d);
    for (const auto &span : common::vspan(r, nr))
        diag::record_label_add(pp::diagnostics(c->p), d, span.b, span.e,
                               nullptr);
    for (const auto &fixit : common::vspan(fx, nfx))
        diag::record_fixit_add(pp::diagnostics(c->p), d, fixit.b, fixit.e,
                               fixit.s, fixit.app);
    return d;
}

/* a diagnostic with ranges and fix-its (clang's rendering, pp.c) */
VFORMAT(8, 9)
CC_PRIVATE void report(cc::Context *c, const char *what, uint32_t loc,
                       const diag::Span *r, int nr, const diag::Fixit *fx,
                       int nfx, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    int lv = 0;
    if (what[0] == 'e') {
        lv = diag::LevelError;
    } else if (what[0] == 'w') {
        lv = diag::LevelWarning;
    } else {
        lv = diag::LevelNote;
    }
    va_list ap;

    if (lv == diag::LevelError)
        cc::report_unknown_tokens(c), cc::report_error_limit(c), c->errors++;
    if (lv != diag::LevelNote)
        c->ndiag++;
    va_start(ap, fmt);
    diag::record_emit(pp::diagnostics(c->p),
                      rec(c, lv, loc, r, nr, fx, nfx, fmt, ap));
    va_end(ap);
}

VFORMAT(3, 4)
CC_PRIVATE void report_note(cc::Context *c, uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    va_start(ap, fmt);
    diag::record_emit(pp::diagnostics(c->p),
                      diag::record_begin_va(pp::diagnostics(c->p),
                                            diag::LevelNote, loc, fmt, ap));
    va_end(ap);
}

/* clang's note on an incomplete struct, union or enum: where it was declared */
CC_PRIVATE void report_forward_note(cc::Context *c, cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);

    while (k == cc::AstTypeArray)
        t = AST_TYPE(c, t)->base, k = AST_TYPE_KIND(c, t);
    if ((k == cc::AstTypeStruct || k == cc::AstTypeUnion ||
         k == cc::AstTypeEnum) &&
        c->types.tags[AST_TYPE(c, t)->aux].loc)
        cc::report_note(c, c->types.tags[AST_TYPE(c, t)->aux].loc,
                        "forward declaration of '%s'", cc::tyname(c, t));
}

const char *const warning_group_all[] = {"all", "most", nullptr};
const char *const warning_group_conversion[] = {"conversion", nullptr};
const char *const warning_group_self_assign[] = {"all", "most", nullptr};

/* a warning clang gives through DiagRuntimeBehavior: inside a function it waits for the
   end of the body (clang's PossiblyUnreachableDiags), elsewhere it goes out now */
CC_PRIVATE void report_runtime(cc::Context *c, diag::Record *d)
{
    if (!c->fn) {
        diag::record_emit(pp::diagnostics(c->p), d);
        return;
    }
    c->rtq.push_back(d);
}

/* the function's body is done */
CC_PRIVATE void report_runtime_flush(cc::Context *c)
{
    for (auto *entry : c->rtq)
        diag::record_emit(pp::diagnostics(c->p), entry);
    c->rtq.clear();
}

/* a warning of clang's flag (on: on by default); false if it is off */
VFORMAT(10, 11)
CC_PRIVATE
bool report_warning(cc::Context *c, const char *flag, bool on,
                    const char *const *groups, uint32_t loc,
                    const diag::Span *r, int nr, const diag::Fixit *fx, int nfx,
                    const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    int lv = diag::warning_level(pp::diagnostics(c->p), flag, on, groups, loc);
    diag::Record *d = nullptr;
    va_list ap;

    if (lv < 0) {
        c->dms = nullptr;
        return false;
    }
    va_start(ap, fmt);
    d = rec(c, lv, loc, r, nr, fx, nfx, fmt, ap);
    va_end(ap);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    diag::record_emit(pp::diagnostics(c->p), d);
    return true;
}

/* A default error that participates in named -W controls and pragmas. */
VFORMAT(7, 8)
CC_PRIVATE
void report_flag_error(cc::Context *c, const char *flag,
                       const char *const *groups, uint32_t loc,
                       const diag::Span *r, int nr, const char *fmt, ...)
{
    int lv = diag::error_level(pp::diagnostics(c->p), flag, groups, loc);
    va_list ap;

    if (lv < 0) {
        c->dms = nullptr;
        return;
    }
    diag::report_site_pc = port::return_address();
    if (lv == diag::LevelError)
        cc::report_unknown_tokens(c), cc::report_error_limit(c), c->errors++;
    c->ndiag++;
    va_start(ap, fmt);
    diag::Record *d = rec(c, lv, loc, r, nr, nullptr, 0, fmt, ap);
    va_end(ap);
    diag::record_flag_set(d, flag);
    d->werror =
        lv == diag::LevelError &&
        diag::warning_error_named(pp::diagnostics(c->p), flag, groups) > 0;
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* a warning record of clang's flag to fill in (labels, help) and diag::record_emit; NULL if off */
VFORMAT(6, 7)
CC_PRIVATE diag::Record *report_warning_begin(cc::Context *c, const char *flag,
                                              bool on,
                                              const char *const *groups,
                                              uint32_t loc, const char *fmt,
                                              ...)
{
    int lv = diag::warning_level(pp::diagnostics(c->p), flag, on, groups, loc);
    diag::Record *d = nullptr;
    va_list ap;

    if (lv < 0) {
        c->dms = nullptr;
        return nullptr;
    }
    if (lv == diag::LevelError)
        cc::report_error_limit(c), c->errors++;
    c->ndiag++;
    va_start(ap, fmt);
    d = diag::record_begin_va(pp::diagnostics(c->p), lv, loc, fmt, ap);
    va_end(ap);
    cc::report_macro_notes_take(c, d);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    return d;
}

/* clang's extension warnings (its ext_* diagnostics): off unless -pedantic or the flag or one
   of its groups is named; whether they are off is kept per flag (wargs are fixed for the TU) */
const char *const warning_group_gnu[] = {"gnu", "pedantic", nullptr};
const char *const warning_group_pedantic[] = {"pedantic", nullptr};

/* every flag cc_extension_is_enabled is asked about, and every group they are in: whether any can be on */
static const auto extension_flags = std::to_array<const char *const>(
    {"c23-extensions", "c2y-extensions", "extra-semi",
     "gnu-conditional-omitted-operand", "gnu-compound-literal-initializer",
     "gnu-empty-struct", "gnu-label-as-value", "gnu-pointer-arith",
     "gnu-statement-expression",
     "gnu-statement-expression-from-macro-expansion",
     "language-extension-token", "pedantic", "pointer-arith",
     "zero-length-array", nullptr});
static const auto extension_groups = std::to_array<const char *const>(
    {"pedantic", "gnu", "pointer-arith", "gnu-statement-expression", nullptr});

CC_PRIVATE bool extension_enabled_slow(cc::Context *c, const char *flag,
                                       const char *const *groups)
{
    uint32_t i = 0;

    if (c->in_extension) /* (clang's ExtensionRAIIObject) */
        return false;
    if (c->ext_off <
        0) { /* off unless an option names one of them ("-Wx", "-Werror=x") */
        int nw = 0;
        const char *const *wa =
            diag::warning_arguments(pp::diagnostics(c->p), &nw);

        c->nenable =
            diag::warning_enabled_count_reference(pp::diagnostics(c->p));
        c->ext_off = 1;
        for (int k = 0; k < nw && c->ext_off; k++) {
            const char *a = wa[k];

            if (a[1] != 'W' || !strncmp(a, "-Wno-", 5))
                continue;
            if (strncmp(a, "-Werror=", 8)) {
                a += 2;
            } else {
                a += 8;
            }
            if (!strcmp(a, "everything"))
                c->ext_off = 0;
            for (i = 0; cc::extension_flags[i] && c->ext_off; i++)
                c->ext_off = strcmp(a, cc::extension_flags[i]) != 0;
            for (i = 0; cc::extension_groups[i] && c->ext_off; i++)
                c->ext_off = strcmp(a, cc::extension_groups[i]) != 0;
        }
    }
    if (c->ext_off >
        0) /* off on the command line: only a "warning"/"error" pragma turns it on */
        return *c->nenable !=
               0; /* (and then diag::warning_level decides by location) */
    if (diag::pragma_count(pp::diagnostics(c->p)))
        return true; /* (a pragma may turn it off somewhere: diag::warning_level decides) */
    for (i = 0; i < c->next_n; i++)
        if (c->next_k[i] == flag)
            return c->next_v[i];
    if (i < std::size(c->next_k)) {
        uint32_t k = 0;

        while (cc::extension_flags[k] && strcmp(cc::extension_flags[k], flag))
            k++;
        if (!cc::extension_flags[k]) { /* (ext_off would hide it) */
            VBUG("ext_on: flag is not in ext_flags");
        }
        c->next_k[i] = flag;
        c->next_v[i] = diag::warning_state(pp::diagnostics(c->p), flag, false,
                                           groups) != 0;
        c->next_n++;
        return c->next_v[i];
    }
    return true;
}

CC_PRIVATE void report_extension(cc::Context *c, const char *flag,
                                 const char *const *groups, uint32_t loc,
                                 const char *fmt, ...)
{
    int lv = 0;
    diag::Record *d = nullptr;
    va_list ap;

    diag::report_site_pc = port::return_address();
    if (!cc::extension_is_enabled(c, flag, groups) ||
        (lv = diag::warning_level(pp::diagnostics(c->p), flag, false, groups,
                                  loc)) < 0) {
        c->dms = nullptr, c->dfx.s = nullptr;
        return;
    }
    if (lv == diag::LevelError)
        cc::report_error_limit(c), c->errors++;
    c->ndiag++;
    va_start(ap, fmt);
    d = diag::record_begin_va(pp::diagnostics(c->p), lv, loc, fmt, ap);
    va_end(ap);
    cc::report_macro_notes_take(c, d);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* a warning for the end of the function body (clang's DiagRuntimeBehavior); ms: the macro note's spelling */
VFORMAT(9, 10)
CC_PRIVATE
void report_runtime_defer(cc::Context *c, const char *flag,
                          const char *const *groups, uint32_t loc,
                          const diag::Span *r, int nr, const char *ms,
                          uint32_t mlen, const char *fmt, ...)
{
    va_list ap;
    int lv = 0;
    diag::Record *d = nullptr;

    diag::report_site_pc = port::return_address();
    if ((lv = diag::warning_level(pp::diagnostics(c->p), flag, true, groups,
                                  loc)) < 0)
        return;
    va_start(ap, fmt);
    d = rec(c, lv, loc, r, nr, nullptr, 0, fmt,
            ap); /* (as cc_report_warning: its macro notes too) */
    va_end(ap);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    if (ms) { /* (a copy: the record waits for the body's end) */
        char *m = static_cast<char *>(cc::heap_allocate(c, mlen + 1));

        memcpy(m, ms, mlen), m[mlen] = 0;
        diag::record_macro_set(d, m, mlen);
    }
    cc::report_runtime(c, d);
}

} // namespace cc
