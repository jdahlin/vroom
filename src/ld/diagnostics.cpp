/*
 * Error and warning output of the linker tools, with the error count and
 * limit, in lld's wording: the one diagnostics function of vld's ELF and
 * Mach-O links, vobjcopy and vnm (struct ld_diagnostics in ld/ld.h; each run
 * has its own), and the ELF linker's two wrappers on its context.
 *
 * This file is part of ld.c's unity TU.
 */
module;

#include <array>
#include <atomic>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "port/sync.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* one line at a time from all threads and all links of the process */
static port::Mutex diagnostics_lock = PORT_MUTEX_INIT;

/* to the caller inside the process; false: there is none */
static VFORMAT(3, 0) bool diagnostic_say(const ld::Diagnostics *d,
                                         const char *kind, const char *fmt,
                                         va_list ap)
{
    if (!d->host)
        return false;
    VLOCK(ld::diagnostics_lock);
    return message_say(d->host,
                       strcmp(kind, "warning") ? common::MessageLevel::Error
                                               : common::MessageLevel::Warning,
                       fmt, ap);
}

static VFORMAT(3, 0) void diagnostic_print(ld::Diagnostics *d, const char *kind,
                                           const char *fmt, va_list ap)
{
    if (diagnostic_say(d, kind, fmt, ap))
        return;
    va_list aq{};
    std::array<char, 512> small;
    char *m = small.data();
    int n = 0;

    va_copy(aq, ap);
    n = vsnprintf(small.data(), sizeof small, fmt, ap);
    if (n >= static_cast<int>(sizeof small) &&
        (m = static_cast<char *>(malloc(static_cast<size_t>(n) + 1))))
        vsnprintf(m, static_cast<size_t>(n) + 1, fmt, aq);
    va_end(aq);
    if (!m)
        m = small.data();
    {
        VLOCK(ld::diagnostics_lock);
        if (d->blank_line_after_multiline) {
            if (d->last_was_multiline)
                fputc('\n', d->error_stream);
            d->last_was_multiline = strchr(m, '\n') != nullptr;
        }
        fprintf(d->error_stream, "%s: %s: %s\n", d->program, kind, m);
    }
    if (m != small.data())
        free(m);
}

/* kind "error" counts against the limit; past it nothing is printed */
void diagnostic_report(ld::Diagnostics *d, const char *kind, const char *fmt,
                       va_list ap)
{
    if (!strcmp(kind, "error")) {
        int n = std::atomic_fetch_add(&d->error_count, 1);
        if (d->error_limit && n >= d->error_limit) {
            if (n == d->error_limit && d->limit_is_announced) {
                VLOCK(ld::diagnostics_lock);
                static constexpr const char *text =
                    "too many errors emitted, stopping now";
                if (d->host)
                    d->host->messages->take(d->host->messages->context,
                                            {.text = text});
                else
                    fprintf(d->error_stream, "%s: error: %s\n", d->program,
                            text);
            }
            return;
        }
    }
    ld::diagnostic_print(d, kind, fmt, ap);
}

void error_report(ld::Context *ctx, const char *fmt, ...)
{
    va_list ap{};
    va_start(ap, fmt);
    ld::diagnostic_report(&ctx->diagnostics, "error", fmt, ap);
    va_end(ap);
}

void warning_report(ld::Context *ctx, const char *fmt, ...)
{
    va_list ap{};
    va_start(ap, fmt);
    const char *kind = "warning";
    if (ctx->options.fatal_warnings)
        kind = "error";
    ld::diagnostic_report(&ctx->diagnostics, kind, fmt, ap);
    va_end(ap);
}

} // namespace ld

} // extern "C++"
