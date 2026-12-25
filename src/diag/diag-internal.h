#pragma once
/* the files of diag/ share this header: what one of them defines and another uses */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/buffer.h"
#include "diag/diag.h"

/* functions one file defines and another calls (external: each file compiles alone) */
#ifndef VPRIV
#define VPRIV
#endif

namespace diag
{

/* ---------------- the source map, asked ---------------- */

inline uint32_t location_line(const Engine *engine, uint32_t loc)
{
    return engine->source->line(engine->source_context, loc);
}
inline bool location_presumed(const Engine *engine, uint32_t loc,
                              const char **name, uint32_t *name_length,
                              uint32_t *line, uint32_t *column)
{
    return engine->source->place(engine->source_context, loc, name, name_length,
                                 line, column);
}
inline bool location_is_in_system_header(const Engine *engine, uint32_t loc)
{
    return engine->source->is_in_system_header(engine->source_context, loc);
}
/* loc is in a file, or at its end */
VPRIV bool location_is_valid(const Engine *engine, uint32_t loc,
                             SourceFile *file);
inline constexpr int include_chain_max = 64;
/* the #includes that led to file, the innermost first: their locations in
   `at` (include_chain_max of them), the count returned */
VPRIV int include_chain(const Engine *engine, const SourceFile &file,
                        uint32_t *at);

/* ---------------- source text ---------------- */

VPRIV uint32_t lstart(const char *s, uint32_t off);
VPRIV uint32_t lend(const char *s, uint32_t size, uint32_t ls);
VPRIV uint32_t columns_width(const char *s, uint32_t b, uint32_t e,
                             uint32_t col);
VPRIV void text_char_repeat(common::Buffer *b, char c, int n);
VPRIV bool snippet_is_padded_at(const char *s, uint32_t ls, uint32_t le,
                                uint32_t x);
/* highlight.cpp: a colour per byte of e's source line [ls, le) (free it), null
   without colour; before byte i (and at i == n, after the last) the switch */
VPRIV uint8_t *source_line_colors(const Engine *engine, const SourceFile *e,
                                  uint32_t ls, uint32_t le);
VPRIV void source_color_switch(common::Buffer *b, const uint8_t *color,
                               uint32_t i, uint32_t n);

/* ---------------- records ---------------- */

VPRIV int level_from_name(const char *what);
VPRIV void record_note_append(Record *d, Record *k);
VPRIV void report_site_text(common::Buffer *b, const void *pc);

/* ---------------- text styles ---------------- */

/* a record's first line, clang's in every style; true and *file when it has a
   source line to show */
VPRIV bool head_render(Engine *engine, common::Buffer *b, const Record *d,
                       SourceFile *file);
VPRIV void clang_record_render(Engine *engine, common::Buffer *b,
                               const Record *d);
VPRIV void clang_render(Engine *engine, common::Buffer *b, Record *d);
VPRIV void narrated_record_render(Engine *engine, common::Buffer *b,
                                  const Record *d);
VPRIV void narrated_render(Engine *engine, common::Buffer *b, Record *d);
VPRIV void fixits_parseable_render(Engine *engine, common::Buffer *b,
                                   const Record *d);
VPRIV void type_diff_render(common::Buffer *b, const Record *d,
                            const char *plain);
VPRIV void record_render_plain(Engine *engine, common::Buffer *b, Record *d);
VPRIV void record_render_color(Engine *engine, common::Buffer *b, Record *d);

/* ---------------- JSON, SARIF, HTML, fix-its ---------------- */

VPRIV void json_string_append(common::Buffer *b, const char *s, size_t n);
VPRIV void json_cstring_append(common::Buffer *b, const char *s);
VPRIV void json_record_flush(Engine *engine);
VPRIV void sarif_log_write(Engine *engine, common::Buffer *b);
VPRIV void html_page_write(Engine *engine, common::Buffer *b);
VPRIV void fixit_output(Engine *engine);

} // namespace diag
