/* The diagnostic record: ids, level names and the builder that fills it. */
module;

#include <array>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/literal.h"
#include "diagnostic-ids.h"

module diag;

import :internal;

extern "C++" {

namespace diag
{

/* ---------------- records ---------------- */

/* vcc's formats and their ids (diagnostic-ids.h, `vtest --gen diagids`) are
   sorted by strcmp: format_id_lookup bisects them */
static constexpr bool format_ids_sorted()
{
    for (size_t i = 1; i < format_ids.size(); i++)
        if (std::string_view(format_ids[i - 1].fmt) >=
            std::string_view(format_ids[i].fmt))
            return false;
    return true;
}
static_assert(format_ids_sorted(),
              "diagnostic-ids.h's formats are sorted and unique");

/* the id of a format (NULL: not in the table) */
static const char *format_id_lookup(const char *fmt)
{
    size_t lo = 0, hi = std::size(format_ids);

    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strcmp(format_ids[mid].fmt, fmt);

        if (!r)
            return format_ids[mid].id;
        if (r < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return nullptr;
}

/* the id of format fmt (for a caller that formats the message itself) */
const char *format_id_find(const char *fmt)
{
    return format_id_lookup(fmt);
}

thread_local const void *report_site_pc;
thread_local const char *
    next_id; /* the next record's id when its format serves several (then NULL) */

static const auto level_names = std::to_array<const char *const>(
    {"note", "remark", "warning", "error", "fatal error"});

const char *level_name(int level)
{
    return level_names[static_cast<size_t>(level)];
}

int level_from_name(const char *what)
{
    switch (what[0]) {
    case 'e':
        return diag::LevelError;
    case 'f':
        return diag::LevelFatal;
    case 'w':
        return diag::LevelWarning;
    case 'r':
        return diag::LevelRemark;
    default:
        return diag::LevelNote;
    }
}

static char *dstr(diag::Engine *engine, const char *s, size_t n)
{
    char *r = static_cast<char *>(common::region_alloc(engine->memory, n + 1));

    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

/* 'v4\x01(vector of 4 'int' values)' -> 'v4' (vector of 4 'int' values) (cc's type names) */
static void message_vector_suffix_append(char *m, size_t cap)
{
    char *x = nullptr;

    while ((x = strchr(m, '\x01'))) {
        char *q = x + 1;
        int dep = 0;

        for (; *q; q++)
            if (*q == '(')
                dep++;
            else if (*q == ')' && !--dep)
                break;
        if (!*q || q[1] != '\'') {
            *x = ' '; /* (not inside quotes: just a space) */
            continue;
        }
        /* x: "\x01(...)'" -> "' (...)" : the same length */
        memmove(x + 2, x + 1,
                static_cast<size_t>(q - x)); /* "(...)" one to the right */
        x[0] = '\'', x[1] = ' ';
        (void)cap;
    }
}

diag::Record *record_begin_va(diag::Engine *engine, int level, uint32_t loc,
                              const char *fmt, va_list ap)
{
    auto *d = static_cast<diag::Record *>(
        common::region_alloc(engine->memory, sizeof(diag::Record)));
    std::array<char, 2048> msg;
    int n = vsnprintf(msg.data(), sizeof(msg), fmt, ap);

    if (n > 0 && memchr(msg.data(), '\x01',
                        static_cast<size_t>(n) < sizeof(msg)
                            ? static_cast<size_t>(n)
                            : sizeof(msg) - 1)) [[unlikely]]
        message_vector_suffix_append(msg.data(),
                                     sizeof(msg)); /* (the same length) */
    memset(d, 0, sizeof(*d));
    d->level = static_cast<uint8_t>(level);
    d->loc = loc;
    d->fmt = fmt;
    d->compares_types = strstr(fmt, "'%s'") &&
                        (strstr(fmt, "type") || strstr(fmt, "incompatible"));
    if (diag::next_id) {
        d->id = diag::next_id;
    } else {
        d->id = format_id_lookup(fmt);
    }
    diag::next_id = nullptr;
    d->track = diag::report_site_pc;
    diag::report_site_pc = nullptr;
    unsigned long selected = 0;
    if (n < 0) {
        selected = 0;
    } else if (static_cast<size_t>(n) < sizeof(msg)) {
        selected = static_cast<size_t>(n);
    } else {
        selected = sizeof(msg) - 1;
    }
    d->msg = dstr(engine, msg.data(), selected);
    return d;
}

diag::Record *record_begin(diag::Engine *engine, int level, uint32_t loc,
                           const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};
    diag::Record *d = nullptr;

    va_start(ap, fmt);
    d = diag::record_begin_va(engine, level, loc, fmt, ap);
    va_end(ap);
    return d;
}

diag::Record *record_text_begin(diag::Engine *engine, int level, uint32_t loc,
                                const char *text, size_t length,
                                const char *flag)
{
    diag::Record *d = diag::record_begin(engine, level, loc, "%s", "");

    d->msg = dstr(engine, text, length);
    if (flag && *flag)
        d->flag = dstr(engine, flag, strlen(flag));
    return d;
}

void record_promoted_set(diag::Record *d)
{
    d->werror = true;
}

void record_nature_set(diag::Record *d, const diag::Nature &nature)
{
    d->flag = *nature.group ? nature.group : nullptr;
    d->werror = d->level == diag::LevelError &&
                nature.mapping != diag::DefaultMapping::Error;
}

void fatal_returns_set(diag::Engine *engine, bool returns)
{
    engine->fatal_returns = returns;
}

void record_label_add(diag::Engine *engine, diag::Record *d, uint32_t b,
                      uint32_t e, const char *label)
{
    if (d->nspan == d->cspan) {
        uint32_t c = 0;
        if (d->cspan) {
            c = d->cspan * 2;
        } else {
            c = 4;
        }
        auto *n = static_cast<diag::RecordSpan *>(
            common::region_alloc(engine->memory, c * sizeof(diag::RecordSpan)));

        if (d->nspan)
            memcpy(n, d->span, d->nspan * sizeof(*n));
        d->span = n, d->cspan = c;
    }
    d->span[d->nspan++] =
        VCC_LITERAL(diag::RecordSpan, b, e,
                    label ? dstr(engine, label, strlen(label)) : NULL);
}

int art_style(const diag::Engine *engine)
{
    if (engine->options->diag_style != diag::StyleVcc) {
        return 0;
    }
    if (engine->options->diag_unicode) {
        return 2;
    }
    return 1;
}

void record_art_set(diag::Engine *engine, diag::Record *d, const char *s,
                    size_t n)
{
    d->art = dstr(engine, s, n);
}

void record_help_set(diag::Engine *engine, diag::Record *d, const char *fmt,
                     ...)
{
    std::array<char, 512> buf;
    va_list ap{};
    int n = 0;

    va_start(ap, fmt);
    n = vsnprintf(buf.data(), sizeof(buf), fmt, ap);
    va_end(ap);
    if (n >= 0)
        d->help =
            dstr(engine, buf.data(),
                 static_cast<size_t>(n) < sizeof(buf) ? static_cast<size_t>(n)
                                                      : sizeof(buf) - 1);
}

/* [b, e) lies in a macro's name in the source: the text to change is in the macro's body,
   which a fix-it at the invocation would not reach (clang drops such fix-its); a range
   that covers the whole invocation and more ("&& MASK") is a fix of the source */

void record_fixit_add(diag::Engine *engine, diag::Record *d, uint32_t b,
                      uint32_t e, const char *s, int app)
{
    if (!(app & diag::ApplicabilityOfName) &&
        engine->source->is_in_macro_name(engine->source_context, b, e))
        [[unlikely]]
        return;
    app &= ~diag::ApplicabilityOfName;
    if (d->nfix == d->cfix) {
        uint32_t c = 0;
        if (d->cfix) {
            c = d->cfix * 2;
        } else {
            c = 4;
        }
        auto *n = static_cast<diag::RecordFixit *>(common::region_alloc(
            engine->memory, c * sizeof(diag::RecordFixit)));

        if (d->nfix)
            memcpy(n, d->fix, d->nfix * sizeof(*n));
        d->fix = n, d->cfix = c;
    }
    d->fix[d->nfix++] = VCC_LITERAL(diag::RecordFixit, b, e,
                                    dstr(engine, s, strlen(s)), (uint8_t)app);
}

void record_flag_set(diag::Record *d, const char *flag)
{
    d->flag = flag;
}

void record_macro_set(diag::Record *d, const char *ms, uint32_t mlen)
{
    d->ms = ms, d->mlen = mlen;
}

void record_note_append(diag::Record *d, diag::Record *k)
{
    if (d->klast)
        d->klast->next = k;
    else
        d->kids = k;
    d->klast = k;
}

/* n among top's notes right after after (top itself: first) */
void record_note_insert(diag::Record *top, diag::Record *after, diag::Record *n)
{
    if (after == top) {
        n->next = top->kids, top->kids = n;
        if (!top->klast)
            top->klast = n;
        return;
    }
    n->next = after->next, after->next = n;
    if (top->klast == after)
        top->klast = n;
}

diag::Record *record_note_add(diag::Engine *engine, diag::Record *d,
                              uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};
    diag::Record *k = nullptr;

    va_start(ap, fmt);
    k = diag::record_begin_va(engine, diag::LevelNote, loc, fmt, ap);
    va_end(ap);
    diag::record_note_append(d, k);
    return k;
}

/* clang: a token from a macro expansion has the caret at the invocation and
   a range over all of it, and a note at the macro's body */

} // namespace diag

} // extern "C++"
