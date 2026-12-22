/* The source map: a location's file entry, presumed file and line, system-header and main-file tests. */
#include "pp-internal.h"
#include "frontend/pp/physical-source.h"
#include "common/buffer.h"
#include <ctype.h>
#include <errno.h>

namespace pp
{

VPRIV const pp::FileEntry *location_file_entry(const pp::Context *p,
                                               uint32_t loc)
{
    uint32_t lo = 0, hi = p->file_count;

    while (hi - lo > 1) {
        uint32_t mid = (lo + hi) / 2;

        if (p->files[mid].location_base <= loc)
            lo = mid;
        else
            hi = mid;
    }
    while (lo > 0 &&
           !p->files[lo]
                .lex_file) /* a dependency-only entry (pp_dependency_add) */
        lo--;
    if (p->file_count) {
        return &p->files[lo];
    }
    return nullptr;
}

const lex::File *physical_source(const Context *p, uint32_t location,
                                 uint32_t *offset)
{
    const FileEntry *e = location_file_entry(p, location);
    if (!e || !e->lex_file || location - e->location_base > e->lex_file->size)
        return nullptr;
    *offset = location - e->location_base;
    return e->lex_file;
}

uint32_t location_included_from(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e)
        return 0;
    return e->included_from;
}

VPRIV uint32_t location_line(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);
    uint32_t l, fe;

    if (!e)
        return 0;
    l = pp::file_line_of_offset(e->lex_file, e->skeleton,
                                loc - e->location_base);
    fe = static_cast<uint32_t>(e - p->files);
    for (uint32_t i = p->line_mark_count; i-- > 0;)
        if (p->line_marks[i].file == fe &&
            p->line_marks[i].offset <= loc - e->location_base)
            return p->line_marks[i].line + (l - p->line_marks[i].physical_line);
    return l;
}

/* the presumed file name at loc in file context fc (#line can change it) */
VPRIV const char *location_presumed_name(const pp::Context *p, uint32_t fe,
                                         uint32_t loc, uint32_t *len)
{
    const pp::FileEntry *e = &p->files[fe];

    for (uint32_t i = p->line_mark_count; i-- > 0;)
        if (p->line_marks[i].file == fe &&
            p->line_marks[i].offset <= loc - e->location_base &&
            p->line_marks[i].name) {
            *len = p->line_marks[i].name_length;
            return p->line_marks[i].name;
        }
    *len = e->name_length;
    return e->name;
}

int location_is_in_system_header(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e || loc - e->location_base > e->lex_file->size)
        return 0;
    /* the last line marker before loc says, if one does; backwards, as the
       one in effect is mostly the latest */
    auto file = static_cast<uint32_t>(e - p->files);
    for (uint32_t i = p->line_mark_count; i-- > 0;) {
        const pp::LineMark *m = &p->line_marks[i];

        if (m->file == file && m->system != pp::LineMarkSystem::None &&
            m->offset <= loc - e->location_base)
            return m->system == pp::LineMarkSystem::System;
    }
    return e->is_system;
}

int location_is_in_main_file(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    return e && e->lex_file == p->files[p->main_file_index].lex_file &&
           loc - e->location_base <= e->lex_file->size;
}

int location_describe(const pp::Context *p, uint32_t loc, const char **name,
                      uint32_t *namelen, uint32_t *line, uint32_t *col)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);
    uint32_t off, b;

    if (!e || loc - e->location_base > e->lex_file->size) {
        *name = "<built-in>", *namelen = 10, *line = *col = 0;
        return 0;
    }
    off = loc - e->location_base;
    for (b = off; b > 0 && e->lex_file->src[b - 1] != '\n'; b--)
        ;
    *line = pp::location_line(p, loc);
    *col = off - b + 1;
    *name = pp::location_presumed_name(p, static_cast<uint32_t>(e - p->files),
                                       loc, namelen);
    return 1;
}

/* ---------------- diagnostics in clang's text format ---------------- */

VPRIV bool location_is_valid(const pp::Context *p, uint32_t loc,
                             const pp::FileEntry **e)
{
    *e = pp::location_file_entry(p, loc);
    return *e && loc >= (*e)->location_base &&
           loc - (*e)->location_base <= (*e)->lex_file->size;
}

} // namespace pp
