/*
 * diag:internal: what the files of diag/ share, one of them defining and another using it.  No file outside the
 * module can import a partition ([module.import]/8).  The declarations stay the global module's, as diag.h's are.
 */
module;

// (the standard library headers that the ones below include: [using.headers]/3)
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <time.h>
#include <type_traits>

module diag:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "common/attributes.h"
#include "common/buffer.h"
#include "common/literal.h"
#include "common/vector.h"
#include "port/cpu.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/module.h"
#include "port/path.h"
#include "diag/diag.h"

namespace diag
{

/* the snippet extras of a report */
void record_info_add(Engine *engine, Record *d, const Info &info);

/* ---------------- the source map, asked ---------------- */

inline uint32_t location_line(const Engine *engine, uint32_t loc)
{
    return engine->source->line(engine->source_context, loc);
}
/* as many of its fixes as are drawn: all or none */
inline uint32_t fixits_drawn(const Engine *engine, const Record *record)
{
    return engine->options->diag_nofixits ? 0 : record->nfix;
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
bool location_is_valid(const Engine *engine, uint32_t loc,
                             SourceFile *file);
inline constexpr int include_chain_max = 64;
/* the #includes that led to file, the innermost first: their locations in
   `at` (include_chain_max of them), the count returned */
int include_chain(const Engine *engine, const SourceFile &file,
                        uint32_t *at);

/* ---------------- source text ---------------- */

uint32_t lstart(const char *s, uint32_t off);
uint32_t lend(const char *s, uint32_t size, uint32_t ls);
uint32_t columns_width(const char *s, uint32_t b, uint32_t e,
                             uint32_t col);
void text_char_repeat(common::Buffer *b, char c, int n);
bool snippet_is_padded_at(const char *s, uint32_t ls, uint32_t le,
                                uint32_t x);
/* highlight.cpp: a colour per byte of e's source line [ls, le) (free it), null
   without colour; before byte i (and at i == n, after the last) the switch */
uint8_t *source_line_colors(const Engine *engine, const SourceFile *e,
                                  uint32_t ls, uint32_t le);
void source_color_switch(common::Buffer *b, const uint8_t *color,
                               uint32_t i, uint32_t n);

/* ---------------- records ---------------- */

int level_from_name(const char *what);
/* text to where the diagnostics go; frees it */
void text_write(const Engine *engine, common::Buffer *text);
void report_site_text(common::Buffer *b, const void *pc);

/* ---------------- text styles ---------------- */

/* a record's first line, clang's in every style; true and *file when it has a
   source line to show */
bool head_render(Engine *engine, common::Buffer *b, const Record *d,
                       SourceFile *file);
void clang_record_render(Engine *engine, common::Buffer *b,
                               const Record *d);
void clang_render(Engine *engine, common::Buffer *b, Record *d);
void narrated_record_render(Engine *engine, common::Buffer *b,
                                  const Record *d);
void narrated_render(Engine *engine, common::Buffer *b, Record *d);
void fixits_parseable_render(Engine *engine, common::Buffer *b,
                                   const Record *d);
void type_diff_render(common::Buffer *b, const Record *d,
                            const char *plain);
void record_render_plain(Engine *engine, common::Buffer *b, Record *d);
void record_render_color(Engine *engine, common::Buffer *b, Record *d);

/* ---------------- JSON, SARIF, HTML, fix-its ---------------- */

void json_string_append(common::Buffer *b, const char *s, size_t n);
void json_cstring_append(common::Buffer *b, const char *s);
void json_record_flush(Engine *engine);
void sarif_log_write(Engine *engine, common::Buffer *b);
void html_page_write(Engine *engine, common::Buffer *b);
void fixit_output(Engine *engine);

} // namespace diag

} // extern "C++"
