/* The narrated style: each record told as sentences. */
module;

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/buffer.h"
#include "diag/diag.h"

module diag;

import :internal;

extern "C++" {

namespace diag
{

static void narrated_place_say(diag::Engine *engine, common::Buffer *b,
                               const char *what, uint32_t loc)
{
    const char *name = nullptr;
    uint32_t nl = 0, line = 0, col = 0;

    if (diag::location_presumed(engine, loc, &name, &nl, &line, &col))
        common::buffer_format_append(b, "%s line %u, column %u", what, line,
                                     col);
}

void narrated_record_render(diag::Engine *engine, common::Buffer *b,
                            const diag::Record *d)
{
    diag::SourceFile e{};

    if (diag::head_render(engine, b, d, &e)) {
        const char *s = e.lex_file->src;
        uint32_t ls = diag::lstart(s, d->loc - e.location_base),
                 le = diag::lend(s, e.lex_file->size, ls);

        common::buffer_format_append(b, "  the source line is: ");
        while (ls < le && (s[ls] == ' ' || s[ls] == '\t'))
            ls++;
        for (uint32_t i = ls; i < le; i++)
            common::buffer_append(b, s[i] == '\t' ? " " : s + i, 1);
        common::buffer_string_append(b, "\n");
        for (uint32_t i = 0; i < d->nspan; i++) {
            if (!d->span[i].label)
                continue;
            common::buffer_string_append(b, "  ");
            narrated_place_say(engine, b, "at", d->span[i].b);
            common::buffer_format_append(b, ": %s\n", d->span[i].label);
        }
        if (d->label) {
            common::buffer_string_append(b, "  ");
            narrated_place_say(engine, b, "at", d->loc);
            common::buffer_format_append(b, ": %s\n", d->label);
        }
    }
    for (uint32_t i = 0; i < d->nfix; i++) {
        const diag::RecordFixit *f = &d->fix[i];

        common::buffer_string_append(b, "  fix: ");
        if (f->b == f->e)
            common::buffer_format_append(b, "insert '%s' ", f->s);
        else if (!*f->s)
            common::buffer_string_append(b, "remove the text ");
        else
            common::buffer_format_append(b, "replace the text with '%s' ",
                                         f->s);
        narrated_place_say(engine, b, "at", f->b);
        common::buffer_string_append(b, "\n");
    }
    if (d->help)
        common::buffer_format_append(b, "  help: %s\n", d->help);
}

/* the pending record (and its notes) to the error stream */

void narrated_render(diag::Engine *engine, common::Buffer *b, diag::Record *d)
{
    diag::narrated_record_render(engine, b, d);
}

} // namespace diag

} // extern "C++"
