/* vcc front end: diagnostics in clang's format, the report entries and their flags */
module;

#include <array>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"
#include "common/fail.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- diagnostics ---------------- */

/* Clang's implicit limit permits 19 errors plus the fatal record; an explicit
 * -ferror-limit=AST_NODE permits AST_NODE errors before the fatal (0 means unlimited). */
void report_error_limit(Context *c)
{
    int lim = pp::option_error_limit(c->p);

    if (!lim)
        lim = 19;
    if (lim > 0 && pp::error_count(c->p) >= lim) {
        diag::Info d = {.what = "fatal error", .loc = UINT32_MAX};

        diag::report_extended(
            pp::diagnostics(c->p), &d,
            "too many errors emitted, stopping now [-ferror-limit=]");
        longjmp(c->bail, 1);
    }
}

void diag(Context *c, uint32_t loc, const char *what, const char *fmt,
          va_list ap)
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
static void report_unknown_tokens(Context *c)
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
void report_error(Context *c, uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    report_unknown_tokens(c);
    report_error_limit(c);
    va_start(ap, fmt);
    diag(c, loc, "error", fmt, ap);
    va_end(ap);
    c->errors++;
}

VFORMAT(3, 4)
VNORETURN void report_fatal(Context *c, uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    report_unknown_tokens(c);
    report_error_limit(c);
    va_start(ap, fmt);
    diag(c, loc, "error", fmt, ap);
    va_end(ap);
    c->errors++;
    recovery_jump(c);
}

/* a record with clang's ranges and fix-its */
/* c->dms to the record (pp moves the location to the macro invocation and adds the
   "expanded from macro" notes at the body token so spelled) */
static void report_macro_notes_take(Context *c, diag::Record *d)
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
const char *punctuator_spelling(int k)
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

static diag::Record *rec(Context *c, int level, uint32_t loc, diag::Spans r,
                         diag::Fixits fx, const char *fmt, va_list ap)
{
    diag::Record *d =
        diag::record_begin_va(pp::diagnostics(c->p), level, loc, fmt, ap);

    report_macro_notes_take(c, d);
    for (const auto &span : r)
        diag::record_label_add(pp::diagnostics(c->p), d, span.b, span.e,
                               nullptr);
    for (const auto &fixit : fx)
        diag::record_fixit_add(pp::diagnostics(c->p), d, fixit.b, fixit.e,
                               fixit.s, fixit.app);
    return d;
}

/* a diagnostic with ranges and fix-its (clang's rendering, pp.c) */
VFORMAT(6, 7)
void report(Context *c, const char *what, uint32_t loc, diag::Spans r,
            diag::Fixits fx, const char *fmt, ...)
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
        report_unknown_tokens(c), report_error_limit(c), c->errors++;
    if (lv != diag::LevelNote)
        c->ndiag++;
    va_start(ap, fmt);
    diag::record_emit(pp::diagnostics(c->p), rec(c, lv, loc, r, fx, fmt, ap));
    va_end(ap);
}

VFORMAT(3, 4)
void report_note(Context *c, uint32_t loc, const char *fmt, ...)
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
void report_forward_note(Context *c, AstQualifiedType t)
{
    int k = type_kind(c, t);

    while (k == AstTypeArray)
        t = type_at(c, t)->base, k = type_kind(c, t);
    if ((k == AstTypeStruct || k == AstTypeUnion || k == AstTypeEnum) &&
        c->types.tags[type_at(c, t)->aux].loc)
        report_note(c, c->types.tags[type_at(c, t)->aux].loc,
                    "forward declaration of '%s'", tyname(c, t));
}

/* a warning clang gives through DiagRuntimeBehavior: inside a function it waits for the
   end of the body (clang's PossiblyUnreachableDiags), elsewhere it goes out now */
void report_runtime(Context *c, diag::Record *d)
{
    if (!c->fn) {
        diag::record_emit(pp::diagnostics(c->p), d);
        return;
    }
    c->rtq.push_back(d);
}

/* the function's body is done */
void report_runtime_flush(Context *c)
{
    for (auto *entry : c->rtq)
        diag::record_emit(pp::diagnostics(c->p), entry);
    c->rtq.clear();
}

/* a warning of clang's flag (on: on by default); false if it is off */
VFORMAT(8, 9)
bool report_warning(Context *c, const char *flag, bool on,
                    diag::WarningGroups groups, uint32_t loc, diag::Spans r,
                    diag::Fixits fx, const char *fmt, ...)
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
    d = rec(c, lv, loc, r, fx, fmt, ap);
    va_end(ap);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    diag::record_emit(pp::diagnostics(c->p), d);
    return true;
}

/* A default error that participates in named -W controls and pragmas. */
VFORMAT(6, 7)
void report_flag_error(Context *c, const char *flag, diag::WarningGroups groups,
                       uint32_t loc, diag::Spans r, const char *fmt, ...)
{
    int lv = diag::error_level(pp::diagnostics(c->p), flag, groups, loc);
    va_list ap;

    if (lv < 0) {
        c->dms = nullptr;
        return;
    }
    diag::report_site_pc = port::return_address();
    if (lv == diag::LevelError)
        report_unknown_tokens(c), report_error_limit(c), c->errors++;
    c->ndiag++;
    va_start(ap, fmt);
    diag::Record *d = rec(c, lv, loc, r, {}, fmt, ap);
    va_end(ap);
    diag::record_flag_set(d, flag);
    d->werror =
        lv == diag::LevelError &&
        diag::warning_error_named(pp::diagnostics(c->p), flag, groups) > 0;
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* a warning record of clang's flag to fill in (labels, help) and diag::record_emit; NULL if off */
VFORMAT(6, 7)
diag::Record *report_warning_begin(Context *c, const char *flag, bool on,
                                   diag::WarningGroups groups, uint32_t loc,
                                   const char *fmt, ...)
{
    int lv = diag::warning_level(pp::diagnostics(c->p), flag, on, groups, loc);
    diag::Record *d = nullptr;
    va_list ap;

    if (lv < 0) {
        c->dms = nullptr;
        return nullptr;
    }
    if (lv == diag::LevelError)
        report_error_limit(c), c->errors++;
    c->ndiag++;
    va_start(ap, fmt);
    d = diag::record_begin_va(pp::diagnostics(c->p), lv, loc, fmt, ap);
    va_end(ap);
    report_macro_notes_take(c, d);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    return d;
}

/* clang's extension warnings (its ext_* diagnostics): off unless -pedantic or the flag or one
   of its groups is named; whether they are off is kept per flag (wargs are fixed for the TU) */

/* every flag cc_extension_is_enabled is asked about, and every group they are in: whether any can be on */
static const auto extension_flags = std::to_array<const char *const>(
    {"c23-extensions", "c2y-extensions", "delimited-escape-sequence-extension",
     "extra-semi", "gnu-conditional-omitted-operand",
     "gnu-compound-literal-initializer", "gnu-empty-struct",
     "gnu-label-as-value", "gnu-pointer-arith", "gnu-statement-expression",
     "gnu-statement-expression-from-macro-expansion",
     "language-extension-token", "pedantic", "pointer-arith",
     "zero-length-array"});
static const auto extension_groups = std::to_array<const char *const>(
    {"pedantic", "gnu", "pointer-arith", "gnu-statement-expression"});

bool extension_enabled_slow(Context *c, const char *flag,
                            diag::WarningGroups groups)
{
    uint32_t i = 0;

    if (c->ext_off <
        0) { /* off unless an option names one of them ("-Wx", "-Werror=x") */
        c->nenable =
            diag::warning_enabled_count_reference(pp::diagnostics(c->p));
        c->ext_off = 1;
        for (const diag::WarningChoice &choice :
             diag::warning_choices(pp::diagnostics(c->p))) {
            const bool turns_on = choice.state == diag::WarningState::On ||
                                  (choice.state == diag::WarningState::Error &&
                                   !choice.group.empty());
            if (!turns_on)
                continue;
            if (choice.group.empty() || choice.group == "everything")
                c->ext_off = 0;
            for (const char *name : extension_flags)
                c->ext_off = c->ext_off && choice.group != name;
            for (const char *name : extension_groups)
                c->ext_off = c->ext_off && choice.group != name;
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
        bool is_known = false;
        for (const char *name : extension_flags)
            is_known = is_known || !strcmp(name, flag);
        if (!is_known) /* (ext_off would hide it) */
            VBUG("ext_on: flag is not in ext_flags");
        c->next_k[i] = flag;
        c->next_v[i] = diag::warning_state(pp::diagnostics(c->p), flag, false,
                                           groups) != 0;
        c->next_n++;
        return c->next_v[i];
    }
    return true;
}

void report_extension(Context *c, const char *flag, diag::WarningGroups groups,
                      uint32_t loc, const char *fmt, ...)
{
    int lv = 0;
    diag::Record *d = nullptr;
    va_list ap;

    diag::report_site_pc = port::return_address();
    if (!extension_is_enabled(c, flag, groups) ||
        (lv = diag::warning_level(pp::diagnostics(c->p), flag, false, groups,
                                  loc)) < 0) {
        c->dms = nullptr, c->dfx.s = nullptr;
        return;
    }
    if (lv == diag::LevelError)
        report_error_limit(c), c->errors++;
    c->ndiag++;
    va_start(ap, fmt);
    d = diag::record_begin_va(pp::diagnostics(c->p), lv, loc, fmt, ap);
    va_end(ap);
    report_macro_notes_take(c, d);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* a warning for the end of the function body (clang's DiagRuntimeBehavior); macro_token: the macro note's spelling */
VFORMAT(7, 8)
void report_runtime_defer(Context *c, const char *flag,
                          diag::WarningGroups groups, uint32_t loc,
                          diag::Spans r, std::string_view macro_token,
                          const char *fmt, ...)
{
    va_list ap;
    int lv = 0;
    diag::Record *d = nullptr;

    diag::report_site_pc = port::return_address();
    if ((lv = diag::warning_level(pp::diagnostics(c->p), flag, true, groups,
                                  loc)) < 0)
        return;
    va_start(ap, fmt);
    d = rec(c, lv, loc, r, {}, fmt,
            ap); /* (as cc_report_warning: its macro notes too) */
    va_end(ap);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    /* (a copy: the record waits for the body's end) */
    if (!macro_token.empty()) {
        char *m = static_cast<char *>(heap_allocate(c, macro_token.size() + 1));

        memcpy(m, macro_token.data(), macro_token.size());
        m[macro_token.size()] = 0;
        diag::record_macro_set(d, m, static_cast<uint32_t>(macro_token.size()));
    }
    report_runtime(c, d);
}

} // namespace cc

} // extern "C++"
