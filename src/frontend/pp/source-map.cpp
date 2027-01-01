/* The source map: a location's file entry, presumed file and line, system-header and main-file tests. */
module;

#include <stdint.h>
#include <string.h>

module pp;

import :internal;

extern "C++" {

namespace pp
{

const pp::FileEntry *location_file_entry(const pp::Context *p, uint32_t loc)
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

uint32_t location_included_from(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e)
        return 0;
    return e->included_from;
}

/* a mark of the file from `offset` on, which is not before its others;
   nullptr: there is no room */
pp::LineMark *line_mark_add(pp::Context *p, uint32_t file, uint32_t offset)
{
    if (p->line_mark_count == LINE_MARKS_MAX)
        return nullptr;
    pp::LineMark *m = &p->line_marks[p->line_mark_count++];
    uint32_t &last = p->files[file].last_line_mark;

    memset(m, 0, sizeof *m);
    m->file = file;
    m->offset = offset;
    m->previous = last;
    if (last) {
        const pp::LineMark *before = &p->line_marks[last - 1];
        /* (as far back again as its two jumps are, when these are alike) */
        const pp::LineMark *jumped = before, *before_that = before;
        if (before->jump)
            jumped = &p->line_marks[before->jump - 1];
        if (jumped->jump)
            before_that = &p->line_marks[jumped->jump - 1];
        m->depth = before->depth + 1;
        m->jump = last;
        if (jumped->jump &&
            before->depth - jumped->depth == jumped->depth - before_that->depth)
            m->jump = jumped->jump;
    }
    last = p->line_mark_count;
    return m;
}

/* the last mark of the file at or before the offset, or nullptr */
static const pp::LineMark *line_mark_at(const pp::Context *p,
                                        const pp::FileEntry *e, uint32_t offset)
{
    uint32_t at = e->last_line_mark;

    while (at) {
        const pp::LineMark *m = &p->line_marks[at - 1];
        if (m->offset <= offset)
            return m;
        at = m->previous;
        if (m->jump && p->line_marks[m->jump - 1].offset > offset)
            at = m->jump;
    }
    return nullptr;
}

static const pp::LineMark *line_mark_before(const pp::Context *p,
                                            const pp::LineMark *m)
{
    if (!m->previous)
        return nullptr;
    return &p->line_marks[m->previous - 1];
}

uint32_t location_line(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);
    uint32_t l = 0;

    if (!e)
        return 0;
    l = pp::file_line_of_offset(e->lex_file, e->skeleton,
                                loc - e->location_base);
    if (const auto *m = pp::line_mark_at(p, e, loc - e->location_base))
        return m->line + (l - m->physical_line);
    return l;
}

/* the presumed file name at loc in file context fc (#line can change it) */
const char *location_presumed_name(const pp::Context *p, uint32_t fe,
                                   uint32_t loc, uint32_t *len)
{
    const pp::FileEntry *e = &p->files[fe];

    for (const auto *m = pp::line_mark_at(p, e, loc - e->location_base); m;
         m = pp::line_mark_before(p, m))
        if (m->name) {
            *len = m->name_length;
            return m->name;
        }
    *len = e->name_length;
    return e->name;
}

int location_is_in_system_header(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e || loc - e->location_base > e->lex_file->size)
        return 0;
    /* the last line marker before loc says, if one does */
    for (const auto *m = pp::line_mark_at(p, e, loc - e->location_base); m;
         m = pp::line_mark_before(p, m))
        if (m->system != pp::LineMarkSystem::None)
            return m->system == pp::LineMarkSystem::System;
    return e->is_system;
}

bool locations_share_file(const pp::Context *p, uint32_t a, uint32_t b)
{
    return pp::location_file_entry(p, a) == pp::location_file_entry(p, b);
}

int location_is_in_main_file(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    return e && e->lex_file == p->files[p->main_file_index].lex_file &&
           loc - e->location_base <= e->lex_file->size;
}

/* (by the order the files were entered in: a header that the cache replays
   has no included_from) */
bool location_is_precompiled(const pp::Context *p, uint32_t loc)
{
    if (!p->options->predef_precompiled ||
        (p->precompiled_end && loc >= p->precompiled_end))
        return false;
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    /* (the main file is entered before <built-in>) */
    return e && e->lex_file != p->files[p->main_file_index].lex_file;
}

int location_describe(const pp::Context *p, uint32_t loc, const char **name,
                      uint32_t *namelen, uint32_t *line, uint32_t *col)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);
    uint32_t off = 0, b = 0;

    if (!e || loc - e->location_base > e->lex_file->size) {
        *name = "<built-in>", *namelen = 10, *line = *col = 0;
        return 0;
    }
    off = loc - e->location_base;
    /* (from the line table, never the text: a value, which what the file
       has become must not change) */
    b = pp::file_line_start_of_offset(e->lex_file, e->skeleton, off);
    *line = pp::location_line(p, loc);
    *col = off - b + 1;
    *name = pp::location_presumed_name(p, static_cast<uint32_t>(e - p->files),
                                       loc, namelen);
    if (e->spelled_path && *name == e->name) { /* (not a #line name) */
        *name = e->spelled_path;
        *namelen = static_cast<uint32_t>(strlen(e->spelled_path));
    }
    return 1;
}

bool location_is_valid(const pp::Context *p, uint32_t loc,
                       const pp::FileEntry **e)
{
    *e = pp::location_file_entry(p, loc);
    if (!*e || loc < (*e)->location_base ||
        loc - (*e)->location_base > (*e)->lex_file->size)
        return false;
    /* (its callers read the text there) */
    pp::file_text_need(*e);
    return true;
}

/* ---------------- what the diagnostics engine asks ---------------- */

static const pp::Context *source_context(const void *context)
{
    return static_cast<const pp::Context *>(context);
}

static bool diagnostic_file(const void *context, uint32_t loc,
                            diag::SourceFile *file)
{
    const pp::Context *p = pp::source_context(context);
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e)
        return false;
    /* (a diagnostic quotes its line) */
    pp::file_text_need(e);
    *file = {.lex_file = e->lex_file,
             .location_base = e->location_base,
             .index = static_cast<uint32_t>(e - p->files),
             .included_from = e->included_from,
             .pragma_state = e->diagnostic_state,
             .is_system = e->is_system != 0};
    return true;
}

static uint32_t diagnostic_line(const void *context, uint32_t loc)
{
    return pp::location_line(pp::source_context(context), loc);
}

static bool diagnostic_place(const void *context, uint32_t loc,
                             const char **name, uint32_t *name_length,
                             uint32_t *line, uint32_t *column)
{
    return pp::location_describe(pp::source_context(context), loc, name,
                                 name_length, line, column) != 0;
}

static bool diagnostic_in_system_header(const void *context, uint32_t loc)
{
    return pp::location_is_in_system_header(pp::source_context(context), loc) !=
           0;
}

static uint32_t diagnostic_token_end(const void *context, uint32_t loc)
{
    return pp::token_end_find(pp::source_context(context), loc);
}

static bool diagnostic_in_macro_name(const void *context, uint32_t begin,
                                     uint32_t end)
{
    return pp::fixit_is_in_macro(pp::source_context(context), begin, end);
}

static void diagnostic_expansion_notes(void *context, diag::Record *top,
                                       diag::Record *record)
{
    pp::expansion_notes_adjust(static_cast<pp::Context *>(context), top,
                               record);
}

constexpr diag::SourceMap diagnostic_source_map = {
    .file = pp::diagnostic_file,
    .line = pp::diagnostic_line,
    .place = pp::diagnostic_place,
    .is_in_system_header = pp::diagnostic_in_system_header,
    .token_end = pp::diagnostic_token_end,
    .is_in_macro_name = pp::diagnostic_in_macro_name,
    .expansion_notes_adjust = pp::diagnostic_expansion_notes,
};

} // namespace pp

} // extern "C++"
