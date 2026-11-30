/* The narrated style: each record told as sentences. */
#include "../frontend/pp/pp-internal.h"
#include "common/buffer.h"
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pp
{

static void diag_narrated_place_say(pp::Context *p, common::Buffer *b,
                                    const char *what, uint32_t loc)
{
    const char *name;
    uint32_t nl, line, col;

    if (pp::diag_location_presumed(p, loc, &name, &nl, &line, &col))
        common::buffer_format_append(b, "%s line %u, column %u", what, line,
                                     col);
}

VPRIV void diag_narrated_record_render(pp::Context *p, common::Buffer *b,
                                       const pp::diag_record *d)
{
    const pp::FileEntry *e;

    if (pp::diag_head_render(p, b, d, &e)) {
        const char *s = e->lex_file->src;
        uint32_t ls = pp::lstart(s, d->loc - e->location_base),
                 le = pp::lend(s, e->lex_file->size, ls);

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
            diag_narrated_place_say(p, b, "at", d->span[i].b);
            common::buffer_format_append(b, ": %s\n", d->span[i].label);
        }
        if (d->label) {
            common::buffer_string_append(b, "  ");
            diag_narrated_place_say(p, b, "at", d->loc);
            common::buffer_format_append(b, ": %s\n", d->label);
        }
    }
    for (uint32_t i = 0; i < d->nfix; i++) {
        const pp::diag_record_fixit *f = &d->fix[i];

        common::buffer_string_append(b, "  fix: ");
        if (f->b == f->e)
            common::buffer_format_append(b, "insert '%s' ", f->s);
        else if (!*f->s)
            common::buffer_string_append(b, "remove the text ");
        else
            common::buffer_format_append(b, "replace the text with '%s' ",
                                         f->s);
        diag_narrated_place_say(p, b, "at", f->b);
        common::buffer_string_append(b, "\n");
    }
    if (d->help)
        common::buffer_format_append(b, "  help: %s\n", d->help);
}

/* the pending record (and its notes) to the error stream */

VPRIV void diag_narrated_render(pp::Context *p, common::Buffer *b,
                                pp::diag_record *d)
{
    pp::diag_narrated_record_render(p, b, d);
}

} // namespace pp
