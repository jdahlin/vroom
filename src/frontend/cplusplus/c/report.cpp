/* vcc front end: diagnostics in clang's format, the report entries and their flags */
module;

#include <array>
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

void diag(Context *c, uint32_t loc, const char *what, const char *fmt,
          va_list ap)
{
    c->ndiag++;
    int level = what[0] == 'e'   ? diag::LevelError
                : what[0] == 'w' ? diag::LevelWarning
                                 : diag::LevelNote;
    diag::record_emit(
        pp::diagnostics(c->p),
        diag::record_begin_va(pp::diagnostics(c->p), level, loc, fmt, ap));
}

/* -Winvalid-pp-token for the unknown tokens read ahead (they always end in an error: here, not per token) */
static void report_unknown_tokens(Context *c)
{
    for (const auto &entry : common::vspan(c->tk.data(), c->ntk)) {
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
    va_list ap{};

    report_unknown_tokens(c);
    va_start(ap, fmt);
    diag(c, loc, "error", fmt, ap);
    va_end(ap);
    c->errors++;
}

VFORMAT(3, 4)
VNORETURN void report_fatal(Context *c, uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};

    report_unknown_tokens(c);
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
    if (c->dms) [[unlikely]] {
        if (*c->dms)
            diag::record_macro_set(d, c->dms,
                                   static_cast<uint32_t>(strlen(c->dms)));
        c->dms = {};
    }
    if (c->dfx.s) [[unlikely]] {
        diag::record_fixit_add(pp::diagnostics(c->p), d, c->dfx.b, c->dfx.e,
                               c->dfx.s, diag::ApplicabilityMachine);
        c->dfx.s = {};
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
        diag::record_label_add(pp::diagnostics(c->p), d, span.b, span.e);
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
    int lv = what[0] == 'e'   ? diag::LevelError
             : what[0] == 'w' ? diag::LevelWarning
                              : diag::LevelNote;
    va_list ap{};

    if (lv == diag::LevelError)
        report_unknown_tokens(c), c->errors++;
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
    va_list ap{};

    va_start(ap, fmt);
    diag::record_emit(pp::diagnostics(c->p),
                      diag::record_begin_va(pp::diagnostics(c->p),
                                            diag::LevelNote, loc, fmt, ap));
    va_end(ap);
}

/* clang's note on an incomplete struct, union or enum: where it was declared */
void report_forward_note(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);

    while (k == AstTypeKind::Array)
        t = type_at(c, t)->base, k = type_kind(c, t);
    if ((k == AstTypeKind::Struct || k == AstTypeKind::Union ||
         k == AstTypeKind::Enum) &&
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

/* the record of a diagnostic that an option or a pragma can change, or
   none: it is off */
static diag::Record *record_of(Context *c, const diag::Nature &nature,
                               uint32_t loc, diag::Spans r, diag::Fixits fx,
                               const char *fmt, va_list ap)
{
    const int level = diag::warning_level(pp::diagnostics(c->p), nature, loc);
    if (level < 0) {
        c->dms = {}, c->dfx.s = {};
        return {};
    }
    /* (a warning that is an error by the options is no violation) */
    if (level == diag::LevelError &&
        nature.mapping == diag::DefaultMapping::Error)
        report_unknown_tokens(c), c->errors++;
    c->ndiag++;
    diag::Record *d = rec(c, level, loc, r, fx, fmt, ap);
    diag::record_nature_set(d, nature);
    return d;
}

/* ... given; false if it is off */
VFORMAT(6, 7)
bool report_warning(Context *c, const diag::Nature &nature, uint32_t loc,
                    diag::Spans r, diag::Fixits fx, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};

    va_start(ap, fmt);
    diag::Record *d = record_of(c, nature, loc, r, fx, fmt, ap);
    va_end(ap);
    if (d)
        diag::record_emit(pp::diagnostics(c->p), d);
    return d;
}

/* ... to fill in (labels, help) and diag::record_emit; none: it is off */
VFORMAT(4, 5)
diag::Record *report_warning_begin(Context *c, const diag::Nature &nature,
                                   uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};

    va_start(ap, fmt);
    diag::Record *d = record_of(c, nature, loc, {}, {}, fmt, ap);
    va_end(ap);
    return d;
}

bool extension_enabled_slow(Context *c, const char *group)
{
    const diag::Engine *engine = pp::diagnostics(c->p);
    if (c->ext_off < 0) {
        c->nenable = diag::warning_enabled_count_reference(engine);
        c->ext_off = !diag::policy_has_extensions(engine->policy);
    }
    /* (with a pragma diag::warning_level decides, by location) */
    return *c->nenable ||
           (!c->ext_off &&
            diag::warning_is_on(engine, diag::extension_of(group)));
}

void report_extension(Context *c, const char *group, uint32_t loc,
                      const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    if (!extension_is_enabled(c, group)) {
        c->dms = {}, c->dfx.s = {};
        return;
    }
    va_list ap{};
    va_start(ap, fmt);
    diag::Record *d =
        record_of(c, diag::extension_of(group), loc, {}, {}, fmt, ap);
    va_end(ap);
    if (d)
        diag::record_emit(pp::diagnostics(c->p), d);
}

/* a warning for the end of the function body (clang's DiagRuntimeBehavior); macro_token: the macro note's spelling */
VFORMAT(6, 7)
void report_runtime_defer(Context *c, const diag::Nature &nature, uint32_t loc,
                          diag::Spans r, std::string_view macro_token,
                          const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};

    va_start(ap, fmt);
    diag::Record *d = record_of(c, nature, loc, r, {}, fmt, ap);
    va_end(ap);
    if (!d)
        return;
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
