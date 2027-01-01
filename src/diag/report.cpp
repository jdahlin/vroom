/* Reporting: the queue, de-duplication, counting, fatal errors and the end of a run. */
module;

#include <array>
#include <errno.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"

module diag;

import :internal;

extern "C++" {

namespace diag
{

VFORMAT(4, 5)
void report_at(diag::Engine *engine, uint32_t loc, const char *what,
               const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};

    va_start(ap, fmt);
    diag::report_va(engine, loc, what, fmt, ap);
    va_end(ap);
}

void report_extended(diag::Engine *engine, const diag::Info *d, const char *fmt,
                     ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap{};

    va_start(ap, fmt);
    diag::report_extended_va(engine, d, fmt, ap);
    va_end(ap);
}

void text_write(const diag::Engine *engine, common::Buffer *text)
{
    const diag::Options &options = *engine->options;

    if (options.output)
        common::buffer_append(options.output, text->p, text->n);
    else if (text->n)
        (void)port::file_write_all(options.errfd ? options.errfd : 2, text->p,
                                   text->n);
    common::buffer_release(text);
}

/* ---------------- exported for the parser ---------------- */

/* -ferror-limit=N, as clang has it: the error after the N-th is a fatal one
   that says so.  It ends the unit, also from within an analysis whose errors
   otherwise return: what is wrong may be a recursion that makes errors without
   an end */
static void error_limit_check(diag::Engine *engine)
{
    const int limit = engine->options->error_limit;
    if (!limit || engine->error_count < limit)
        return;
    engine->limit_reached = true;
    engine->fatal_returns = false;
    const diag::Info no_place = {.what = "fatal error", .loc = UINT32_MAX};
    diag::report_extended(
        engine, &no_place,
        "too many errors emitted, stopping now [-ferror-limit=]");
}

void record_emit(diag::Engine *engine, diag::Record *d)
{
    if (d->level == diag::LevelError && !engine->limit_reached)
        error_limit_check(engine);
    /* (preprocessed text goes on after it: nothing more is said) */
    if (engine->limit_reached && d->level != diag::LevelFatal)
        return;
    diag::Record *top = d;
    common::Buffer b = {.p = nullptr};

    if (d->level == diag::LevelNote && engine->tail)
        diag::record_note_append(top = engine->tail,
                                 d); /* a note reported after its diagnostic */
    else {
        if (engine->tail)
            engine->tail->next = d;
        else
            engine->head = d;
        engine->tail = d;
    }
    engine->source->expansion_notes_adjust(engine->source_context, top, d);
    if (top->dup)
        return; /* a note of a left-out warning */
    if (engine->options->verify_prefix_count) {
        /* kept for pp::diagnostics_finish */
    } else if (engine->options->diag_format == diag::FormatJson) {
        /* a record is written when it is complete: at the next one or at the end */
        if (d == top)
            diag::json_record_flush(engine), engine->pending_structured = d;
    } else if (engine->options->diag_format == diag::FormatText &&
               engine->options->diag_style == diag::StyleVcc) {
        /* rendered when the next record starts (or at the end): its notes come first */
        if (d == top) {
            diag::pending_text_flush(engine);
            engine->pending_text = d;
        }
    } else if (engine->options->diag_format != diag::FormatSarif &&
               engine->options->diag_format != diag::FormatRecords) {
        void (*selected)(diag::Engine *, common::Buffer *, diag::Record *) =
            nullptr;
        if (engine->options->diag_style == diag::StyleNarrated) {
            selected = diag::narrated_render;
        } else {
            selected = diag::clang_render;
        }
        void (*r)(diag::Engine *, common::Buffer *, diag::Record *) = selected;

        if (!top->emitted)
            r(engine, &b, top), top->emitted = 1;
        for (diag::Record *k = top->kids; k; k = k->next)
            if (!k->emitted)
                r(engine, &b, k), k->emitted = 1;
        diag::text_write(engine, &b);
    }
    if (d->level >= diag::LevelError)
        engine->error_count++;
    else if (d->level == diag::LevelWarning)
        engine->warning_count++;
    if (d->level == diag::LevelFatal && !engine->options->fatal_continue &&
        !engine->fatal_returns) {
        diag::finish(engine);
        if (engine->fatal_jump)
            longjmp(*engine->fatal_jump, 1);
        exit(1);
    }
}

/* ---------------- the info wrappers ---------------- */

void record_info_add(diag::Engine *engine, diag::Record *d,
                     const diag::Info &info)
{
    for (const diag::Span &span : info.r)
        diag::record_label_add(engine, d, span.b, span.e);
    for (const diag::Fixit &fixit : info.fx)
        diag::record_fixit_add(engine, d, fixit.b, fixit.e, fixit.s, fixit.app);
    diag::record_macro_set(d, info.macro_token.data(),
                           static_cast<uint32_t>(info.macro_token.size()));
}

void report_extended_va(diag::Engine *engine, const diag::Info *di,
                        const char *fmt, va_list ap)
{
    diag::Record *d = diag::record_begin_va(
        engine, diag::level_from_name(di->what), di->loc, fmt, ap);

    record_info_add(engine, d, *di);
    diag::record_emit(engine, d);
}

void report_placeless_va(diag::Engine *engine, const char *fmt, va_list ap)
{
    diag::Record *d =
        diag::record_begin_va(engine, diag::LevelError, 0, fmt, ap);

    d->no_snippet = 1;
    diag::record_emit(engine, d);
}

void report_va(diag::Engine *engine, uint32_t loc, const char *what,
               const char *fmt, va_list ap)
{
    diag::record_emit(engine,
                      diag::record_begin_va(engine, diag::level_from_name(what),
                                            loc, fmt, ap));
}

void summary_print(diag::Engine *engine)
{
    std::array<char, 192> b;
    int n = 0;
    common::Buffer text = {};

    diag::finish(engine);
    if (engine->options->diag_format == diag::FormatJson ||
        engine->options->diag_format == diag::FormatSarif ||
        engine->options->diag_format == diag::FormatRecords)
        return; /* the records say it */
    if (engine->warning_count && engine->error_count)
        n = snprintf(
            b.data(), sizeof(b), "%d warning%s and %d error%s generated.\n",
            engine->warning_count, engine->warning_count > 1 ? "s" : "",
            engine->error_count, engine->error_count > 1 ? "s" : "");
    else if (engine->error_count)
        n = snprintf(b.data(), sizeof(b), "%d error%s generated.\n",
                     engine->error_count, engine->error_count > 1 ? "s" : "");
    else if (engine->warning_count)
        n = snprintf(b.data(), sizeof(b), "%d warning%s generated.\n",
                     engine->warning_count,
                     engine->warning_count > 1 ? "s" : "");
    if (n)
        common::buffer_append(&text, b.data(), static_cast<size_t>(n));
    if (engine->closing_note)
        common::buffer_format_append(&text, "vcc: note: %s\n",
                                     engine->closing_note);
    diag::text_write(engine, &text);
}

void closing_note_set(diag::Engine *engine, const char *text)
{
    engine->closing_note = text;
}

/* the macro id is defined now */

static void write_file(diag::Engine *engine, const char *f,
                       const common::Buffer *b)
{
    int out = 0;
    std::array<char, 4096> path;

    if (!port::path_is_absolute(f) && engine->options->cwd)
        snprintf(path.data(), sizeof(path), "%s/%s", engine->options->cwd, f),
            f = path.data();
    bool written = (out = port::file_create(f, 0644)) >= 0 &&
                   port::file_write_all(out, b->p, b->n);
    if (!written) {
        common::Buffer text = {};
        common::buffer_format_append(
            &text, "vcc: error: cannot write '%s': %s\n", f, strerror(errno));
        diag::text_write(engine, &text);
    }
    if (out >= 0)
        port::file_close(out);
}

void finish(diag::Engine *engine)
{
    if (engine->finished)
        return;
    engine->finished = true;
    diag::pending_text_flush(engine);
    diag::json_record_flush(engine);
    if (engine->options->diag_patch || engine->options->fix_apply) [[unlikely]]
        diag::fixit_output(engine);
    if (engine->options->diag_format == diag::FormatSarif ||
        engine->options->sarif_file) {
        common::Buffer b = {.p = nullptr};

        diag::sarif_log_write(engine, &b);
        if (engine->options->sarif_file)
            write_file(engine, engine->options->sarif_file, &b);
        if (engine->options->diag_format == diag::FormatSarif)
            diag::text_write(engine, &b);
        else
            common::buffer_release(&b);
    }
    if (engine->options->html_file != nullptr) [[unlikely]] {
        common::Buffer b = {.p = nullptr};

        diag::html_page_write(engine, &b);
        write_file(engine, engine->options->html_file, &b);
        free(b.p);
    }
}

} // namespace diag

} // extern "C++"
