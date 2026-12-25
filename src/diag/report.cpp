/* Reporting: the queue, de-duplication, counting, fatal errors and the end of a run. */
#include <array>
#include "common/attributes.h"
#include "port/path.h"
#include "port/fd.h"
#include "../frontend/pp/pp-internal.h"
#include "common/buffer.h"
#include "port/cpu.h"
#include <ctype.h>
#include <errno.h>

namespace pp
{

VFORMAT(4, 5)
VPRIV void diag_report(pp::Context *p, uint32_t loc, const char *what,
                       const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    va_list ap;

    va_start(ap, fmt);
    pp::diag_report_va(p, loc, what, fmt, ap);
    va_end(ap);
}

void diag_report_extended(pp::Context *p, const pp::DiagInfo *d,
                          const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    va_list ap;

    va_start(ap, fmt);
    pp::diag_report_extended_va(p, d, fmt, ap);
    va_end(ap);
}

/* ---------------- exported for the parser ---------------- */

void diag_record_emit(pp::Context *p, pp::DiagRecord *d)
{
    int fd;
    if (p->options->errfd) {
        fd = p->options->errfd;
    } else {
        fd = 2;
    }
    pp::DiagRecord *top = d;
    common::Buffer b = {.p = nullptr};

    if (d->level == pp::DiagLevelNote && p->diagnostic_tail)
        pp::diag_record_note_append(
            top = p->diagnostic_tail,
            d); /* a note reported after its diagnostic */
    else {
        if (p->diagnostic_tail)
            p->diagnostic_tail->next = d;
        else
            p->diagnostic_head = d;
        p->diagnostic_tail = d;
    }
    pp::expansion_notes_adjust(p, top, d);
    if (top->dup)
        return; /* a note of a left-out warning */
    if (p->options->diag_format == pp::DiagFormatJson) {
        /* a record is written when it is complete: at the next one or at the end */
        if (d == top)
            pp::diag_json_record_flush(p), p->diagnostic_pending_structured = d;
    } else if (p->options->diag_format == pp::DiagFormatText &&
               p->options->diag_style == pp::DiagStyleVcc) {
        /* rendered when the next record starts (or at the end): its notes come first */
        if (d == top) {
            pp::diag_vcc_flush(p);
            p->diagnostic_pending_text = d;
        }
    } else if (p->options->diag_format != pp::DiagFormatSarif) {
        void (*selected)(pp::Context *, common::Buffer *, pp::DiagRecord *);
        if (p->options->diag_style == pp::DiagStyleNarrated) {
            selected = pp::diag_narrated_render;
        } else {
            selected = pp::diag_clang_render;
        }
        void (*r)(pp::Context *, common::Buffer *, pp::DiagRecord *) = selected;

        if (!top->emitted)
            r(p, &b, top), top->emitted = 1;
        for (pp::DiagRecord *k = top->kids; k; k = k->next)
            if (!k->emitted)
                r(p, &b, k), k->emitted = 1;
        (void)port::file_write_all(fd, b.p, b.n);
        free(b.p);
    }
    if (d->level >= pp::DiagLevelError)
        p->error_count++;
    else if (d->level == pp::DiagLevelWarning)
        p->warning_count++;
    if (d->level == pp::DiagLevelFatal && !p->options->fatal_continue &&
        !p->diagnostic_fatal_returns) {
        pp::diag_finish(p);
        if (p->fatal_jump)
            longjmp(*p->fatal_jump, 1);
        exit(1);
    }
}

/* ---------------- the diag_info wrappers ---------------- */

void diag_report_extended_va(pp::Context *p, const pp::DiagInfo *di,
                             const char *fmt, va_list ap)
{
    pp::DiagRecord *d = pp::diag_record_begin_va(
        p, pp::diag_level_from_name(di->what), di->loc, fmt, ap);

    for (int i = 0; i < di->nr; i++)
        pp::diag_record_label_add(p, d, di->r[i].b, di->r[i].e, nullptr);
    for (int i = 0; i < di->nfx; i++)
        pp::diag_record_fixit_add(p, d, di->fx[i].b, di->fx[i].e, di->fx[i].s,
                                  di->fx[i].app);
    pp::diag_record_macro_set(d, di->ms, di->mlen);
    pp::diag_record_emit(p, d);
}

void diag_report_placeless_va(pp::Context *p, const char *fmt, va_list ap)
{
    pp::DiagRecord *d =
        pp::diag_record_begin_va(p, pp::DiagLevelError, 0, fmt, ap);

    d->no_snippet = 1;
    pp::diag_record_emit(p, d);
}

void diag_report_va(pp::Context *p, uint32_t loc, const char *what,
                    const char *fmt, va_list ap)
{
    pp::diag_record_emit(
        p, pp::diag_record_begin_va(p, pp::diag_level_from_name(what), loc, fmt,
                                    ap));
}

void diag_summary_print(pp::Context *p)
{
    int fd;
    if (p->options->errfd) {
        fd = p->options->errfd;
    } else {
        fd = 2;
    }
    std::array<char, 192> b;
    int n = 0;

    pp::diag_finish(p);
    if (p->options->diag_format == pp::DiagFormatJson ||
        p->options->diag_format == pp::DiagFormatSarif)
        return; /* the records say it */
    if (p->warning_count && p->error_count)
        n = snprintf(b.data(), sizeof(b),
                     "%d warning%s and %d error%s generated.\n",
                     p->warning_count, p->warning_count > 1 ? "s" : "",
                     p->error_count, p->error_count > 1 ? "s" : "");
    else if (p->error_count)
        n = snprintf(b.data(), sizeof(b), "%d error%s generated.\n",
                     p->error_count, p->error_count > 1 ? "s" : "");
    else if (p->warning_count)
        n = snprintf(b.data(), sizeof(b), "%d warning%s generated.\n",
                     p->warning_count, p->warning_count > 1 ? "s" : "");
    if (n)
        (void)!port::file_write_bytes(
            fd, b.data(),
            static_cast<size_t>(n < static_cast<int>(sizeof(b))
                                    ? n
                                    : static_cast<int>(sizeof(b)) - 1));
    if (p->diagnostic_closing_note)
        dprintf(fd, "vcc: note: %s\n", p->diagnostic_closing_note);
}

void diag_closing_note(pp::Context *p, const char *text)
{
    p->diagnostic_closing_note = text;
}

/* the macro id is defined now */

static void write_file(pp::Context *p, const char *f, const common::Buffer *b)
{
    int fd = p->options->errfd ? p->options->errfd : 2, out;
    std::array<char, 4096> path;

    if (!port::path_is_absolute(f) && p->options->cwd)
        snprintf(path.data(), sizeof(path), "%s/%s", p->options->cwd, f),
            f = path.data();
    bool written = (out = port::file_create(f, 0644)) >= 0 &&
                   port::file_write_all(out, b->p, b->n);
    if (!written)
        dprintf(fd, "vcc: error: cannot write '%s': %s\n", f, strerror(errno));
    if (out >= 0)
        port::file_close(out);
}

void diag_finish(pp::Context *p)
{
    int fd;
    if (p->options->errfd) {
        fd = p->options->errfd;
    } else {
        fd = 2;
    }

    if (p->diagnostic_finished)
        return;
    p->diagnostic_finished = true;
    pp::diag_vcc_flush(p);
    pp::diag_json_record_flush(p);
    if (p->options->diag_patch || p->options->fix_apply) [[unlikely]]
        pp::diag_fixit_output(p);
    if (p->options->diag_format == pp::DiagFormatSarif ||
        p->options->sarif_file) {
        common::Buffer b = {.p = nullptr};

        pp::diag_sarif_log_write(p, &b);
        if (p->options->diag_format == pp::DiagFormatSarif)
            (void)port::file_write_all(fd, b.p, b.n);
        if (p->options->sarif_file)
            write_file(p, p->options->sarif_file, &b);
        free(b.p);
    }
    if (p->options->html_file != nullptr) [[unlikely]] {
        common::Buffer b = {.p = nullptr};

        pp::diag_html_page_write(p, &b);
        write_file(p, p->options->html_file, &b);
        free(b.p);
    }
}

} // namespace pp
