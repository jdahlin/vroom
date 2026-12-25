/* The diagnostic record: ids, level names and the builder that fills it. */
#include <array>
#include "common/literal.h"
#include "../frontend/pp/pp-internal.h"
#include "common/buffer.h"
#include "port/cpu.h"
#include <ctype.h>
#include <errno.h>

namespace pp
{

/* ---------------- records ---------------- */

/* vcc's formats and their ids (`vtest --gen diagids`) */
static const struct DiagFormatIdEntry {
    const char *fmt, *id;
} diag_format_ids[] = {
#define DID(n, lex_byte_class_table, grp)
#define DFMT(f, n) {f, #n},
#include "diagnostic-ids.inc"
#undef DID
#undef DFMT
};

/* the id of a format (NULL: not in the table) */
static const char *diag_format_id_lookup(const char *fmt)
{
    size_t lo = 0, hi = std::size(diag_format_ids);

    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strcmp(diag_format_ids[mid].fmt, fmt);

        if (!r)
            return diag_format_ids[mid].id;
        if (r < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return nullptr;
}

/* the id of format fmt (for a caller that formats the message itself) */
const char *diag_format_id_find(const char *fmt)
{
    return diag_format_id_lookup(fmt);
}

thread_local const void *diag_report_site_pc;
thread_local const char *
    diag_next_id; /* the next record's id when its format serves several (then NULL) */

static const auto diag_level_names = std::to_array<const char *const>(
    {"note", "remark", "warning", "error", "fatal error"});

const char *diag_level_name(int level)
{
    return diag_level_names[static_cast<size_t>(level)];
}

VPRIV int diag_level_from_name(const char *what)
{
    switch (what[0]) {
    case 'e':
        return pp::DiagLevelError;
    case 'f':
        return pp::DiagLevelFatal;
    case 'w':
        return pp::DiagLevelWarning;
    case 'r':
        return pp::DiagLevelRemark;
    default:
        return pp::DiagLevelNote;
    }
}

static char *dstr(pp::Context *p, const char *s, size_t n)
{
    char *r =
        static_cast<char *>(common::region_alloc(&p->permanent_region, n + 1));

    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

/* 'v4\x01(vector of 4 'int' values)' -> 'v4' (vector of 4 'int' values) (cc's type names) */
static void diag_message_vector_suffix_append(char *m, size_t cap)
{
    char *x;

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

pp::DiagRecord *diag_record_begin_va(pp::Context *p, int level, uint32_t loc,
                                     const char *fmt, va_list ap)
{
    auto *d = static_cast<pp::DiagRecord *>(
        common::region_alloc(&p->permanent_region, sizeof(pp::DiagRecord)));
    std::array<char, 2048> msg;
    int n = vsnprintf(msg.data(), sizeof(msg), fmt, ap);

    if (n > 0 && memchr(msg.data(), '\x01',
                        static_cast<size_t>(n) < sizeof(msg)
                            ? static_cast<size_t>(n)
                            : sizeof(msg) - 1)) [[unlikely]]
        diag_message_vector_suffix_append(msg.data(),
                                          sizeof(msg)); /* (the same length) */
    memset(d, 0, sizeof(*d));
    d->level = static_cast<uint8_t>(level);
    d->loc = loc;
    d->fmt = fmt;
    if (pp::diag_next_id) {
        d->id = pp::diag_next_id;
    } else {
        d->id = diag_format_id_lookup(fmt);
    }
    pp::diag_next_id = nullptr;
    d->track = pp::diag_report_site_pc;
    pp::diag_report_site_pc = nullptr;
    unsigned long selected;
    if (n < 0) {
        selected = 0;
    } else if (static_cast<size_t>(n) < sizeof(msg)) {
        selected = static_cast<size_t>(n);
    } else {
        selected = sizeof(msg) - 1;
    }
    d->msg = dstr(p, msg.data(), selected);
    return d;
}

pp::DiagRecord *diag_record_begin(pp::Context *p, int level, uint32_t loc,
                                  const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    va_list ap;
    pp::DiagRecord *d;

    va_start(ap, fmt);
    d = pp::diag_record_begin_va(p, level, loc, fmt, ap);
    va_end(ap);
    return d;
}

pp::DiagRecord *diag_record_text_begin(pp::Context *p, int level, uint32_t loc,
                                       const char *text, size_t length,
                                       const char *flag)
{
    pp::DiagRecord *d = pp::diag_record_begin(p, level, loc, "%s", "");

    d->msg = dstr(p, text, length);
    if (flag && *flag)
        d->flag = dstr(p, flag, strlen(flag));
    return d;
}

void diag_record_promoted_set(pp::DiagRecord *d)
{
    d->werror = true;
}

void diag_fatal_returns(pp::Context *p)
{
    p->diagnostic_fatal_returns = true;
}

void diag_record_label_add(pp::Context *p, pp::DiagRecord *d, uint32_t b,
                           uint32_t e, const char *label)
{
    if (d->nspan == d->cspan) {
        uint32_t c;
        if (d->cspan) {
            c = d->cspan * 2;
        } else {
            c = 4;
        }
        auto *n = static_cast<pp::DiagRecordSpan *>(common::region_alloc(
            &p->permanent_region, c * sizeof(pp::DiagRecordSpan)));

        if (d->nspan)
            memcpy(n, d->span, d->nspan * sizeof(*n));
        d->span = n, d->cspan = c;
    }
    d->span[d->nspan++] = VCC_LITERAL(
        pp::DiagRecordSpan, b, e, label ? dstr(p, label, strlen(label)) : NULL);
}

int diag_art_style(const pp::Context *p)
{
    if (p->options->diag_style != pp::DiagStyleVcc) {
        return 0;
    }
    if (p->options->diag_unicode) {
        return 2;
    }
    return 1;
}

void diag_record_art_set(pp::Context *p, pp::DiagRecord *d, const char *s,
                         size_t n)
{
    d->art = dstr(p, s, n);
}

void diag_record_help_set(pp::Context *p, pp::DiagRecord *d, const char *fmt,
                          ...)
{
    std::array<char, 512> buf;
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf.data(), sizeof(buf), fmt, ap);
    va_end(ap);
    if (n >= 0)
        d->help =
            dstr(p, buf.data(),
                 static_cast<size_t>(n) < sizeof(buf) ? static_cast<size_t>(n)
                                                      : sizeof(buf) - 1);
}

/* [b, e) lies in a macro's name in the source: the text to change is in the macro's body,
   which a fix-it at the invocation would not reach (clang drops such fix-its); a range
   that covers the whole invocation and more ("&& MASK") is a fix of the source */

void diag_record_fixit_add(pp::Context *p, pp::DiagRecord *d, uint32_t b,
                           uint32_t e, const char *s, int app)
{
    if (!(app & DIAG_APPLICABILITY_NAME) && pp::fixit_is_in_macro(p, b, e))
        [[unlikely]]
        return;
    app &= ~DIAG_APPLICABILITY_NAME;
    if (d->nfix == d->cfix) {
        uint32_t c;
        if (d->cfix) {
            c = d->cfix * 2;
        } else {
            c = 4;
        }
        auto *n = static_cast<pp::DiagRecordFixit *>(common::region_alloc(
            &p->permanent_region, c * sizeof(pp::DiagRecordFixit)));

        if (d->nfix)
            memcpy(n, d->fix, d->nfix * sizeof(*n));
        d->fix = n, d->cfix = c;
    }
    d->fix[d->nfix++] = VCC_LITERAL(pp::DiagRecordFixit, b, e,
                                    dstr(p, s, strlen(s)), (uint8_t)app);
}

void diag_record_flag_set(pp::DiagRecord *d, const char *flag)
{
    d->flag = flag;
}

void diag_record_macro_set(pp::DiagRecord *d, const char *ms, uint32_t mlen)
{
    d->ms = ms, d->mlen = mlen;
}

VPRIV void diag_record_note_append(pp::DiagRecord *d, pp::DiagRecord *k)
{
    if (d->klast)
        d->klast->next = k;
    else
        d->kids = k;
    d->klast = k;
}

/* n among top's notes right after after (top itself: first) */
VPRIV void diag_record_note_insert(pp::DiagRecord *top, pp::DiagRecord *after,
                                   pp::DiagRecord *n)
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

pp::DiagRecord *diag_record_note_add(pp::Context *p, pp::DiagRecord *d,
                                     uint32_t loc, const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    va_list ap;
    pp::DiagRecord *k;

    va_start(ap, fmt);
    k = pp::diag_record_begin_va(p, pp::DiagLevelNote, loc, fmt, ap);
    va_end(ap);
    pp::diag_record_note_append(d, k);
    return k;
}

/* clang: a token from a macro expansion has the caret at the invocation and
   a range over all of it, and a note at the macro's body */

} // namespace pp
