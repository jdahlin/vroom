/* JSON lines. */
module;

#include <array>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/fd.h"
#include "common/attributes.h"
#include "port/file.h"
#include "common/buffer.h"
#include "diag/diag.h"

module diag;

import :internal;

extern "C++" {

namespace diag
{

/*
 * vcc preprocessor: diagnostic records as JSON lines.
 *
 * -fdiagnostics-format=json writes one record per line on stderr when it is
 * complete (its notes are children): id, level, flag, message, location,
 * label, spans, fix-its with their applicability, the include stack, and
 * "rendered", the record's text exactly as the text output would print it
 * (with its include stack), so a tool never renders.  A location carries the
 * presumed file, line and byte column as the text shows them, and the
 * physical path and byte offset: the text can be rebuilt
 * from the record and the source alone.
 *
 * -fdiagnostics-format=sarif writes the TU's SARIF log on stderr at the end
 * instead of text; -fdiagnostics-add-output=sarif:file=F writes it to F as
 * well as the text.  Columns are Unicode code points (columnKind), regions
 * end exclusive, notes and secondary spans are relatedLocations, the include
 * chain is relatedLocations with an "isIncludedBy" relationship, fix-its are
 * fixes.  -fdiagnostics-add-output=html:file=F writes a standalone page of the
 * records as the vcc style shows them, in colour.  Only the
 * error path runs any of this.
 */

void json_string_append(common::Buffer *b, const char *s, size_t n)
{
    static constexpr char hex[] = "0123456789abcdef";

    common::buffer_string_append(b, "\"");
    for (size_t i = 0; i < n; i++) {
        auto c = static_cast<unsigned char>(s[i]);

        if (c == '"' || c == '\\') {
            std::array<char, 2> e = {'\\', static_cast<char>(c)};

            common::buffer_append(b, e.data(), 2);
        } else if (c == '\n')
            common::buffer_string_append(b, "\\n");
        else if (c == '\t')
            common::buffer_string_append(b, "\\t");
        else if (c < 0x20 || c == 0x7f) {
            char e[6] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 15]};

            common::buffer_append(b, e, 6);
        } else
            common::buffer_append(b, &s[i], 1);
    }
    common::buffer_string_append(b, "\"");
}

void json_cstring_append(common::Buffer *b, const char *s)
{
    if (s)
        diag::json_string_append(b, s, strlen(s));
    else
        common::buffer_string_append(b, "null");
}

static const auto json_level_names = std::to_array<const char *const>(
    {"note", "remark", "warning", "error", "fatal error"});
static const auto json_applicability_names = std::to_array<const char *const>(
    {"unspecified", "machine", "maybe", "placeholder"});

/* {"file", "line", "column", "path", "offset"}, {"file": null} outside any file, null for none */
static void json_location_append(diag::Engine *engine, common::Buffer *b,
                                 uint32_t loc)
{
    diag::SourceFile e{};
    const char *name = nullptr;
    uint32_t nl = 0, line = 0, col = 0;

    if (loc == UINT32_MAX) {
        common::buffer_string_append(b, "null");
        return;
    }
    if (!diag::location_is_valid(engine, loc, &e) ||
        !diag::location_presumed(engine, loc, &name, &nl, &line, &col)) {
        common::buffer_string_append(b, "{\"file\":null}");
        return;
    }
    common::buffer_string_append(b, "{\"file\":");
    diag::json_string_append(b, name, nl);
    common::buffer_format_append(b, R"(,"line":%u,"column":%u,"path":)", line,
                                 col);
    diag::json_cstring_append(b, e.lex_file->path);
    common::buffer_format_append(b, ",\"offset\":%u}", loc - e.location_base);
}

/* the include stack of loc, outermost first: [{"file", "line"}] */
static void json_include_stack_append(diag::Engine *engine, common::Buffer *b,
                                      uint32_t loc)
{
    std::array<uint32_t, diag::include_chain_max> chain{};
    diag::SourceFile e{};
    int n = 0;

    common::buffer_string_append(b, "[");
    if (loc != UINT32_MAX && diag::location_is_valid(engine, loc, &e))
        n = diag::include_chain(engine, e, chain.data());
    for (int i = n, first = 1; i-- > 0;) {
        const char *name = nullptr;
        uint32_t nl = 0, line = 0, col = 0;

        if (!diag::location_presumed(engine, chain[static_cast<size_t>(i)],
                                     &name, &nl, &line, &col))
            continue;
        const char *selected = nullptr;
        if (first) {
            selected = "{\"file\":";
        } else {
            selected = ",{\"file\":";
        }
        common::buffer_string_append(b, selected);
        diag::json_string_append(b, name, nl);
        common::buffer_format_append(b, ",\"line\":%u}", line);
        first = 0;
    }
    common::buffer_string_append(b, "]");
}

/* top: 0 a child, 1 a record, 2 a record without "rendered" */
static void json_record_append(diag::Engine *engine, common::Buffer *b,
                               const diag::Record *d, int top)
{
    common::buffer_string_append(b, "{\"id\":");
    diag::json_cstring_append(b, d->id);
    common::buffer_format_append(b, R"(,"level":"%s","flag":)",
                                 json_level_names[d->level]);
    diag::json_cstring_append(b, d->flag);
    const char *selected = nullptr;
    if (d->werror) {
        selected = "true";
    } else {
        selected = "false";
    }
    common::buffer_format_append(b, R"(,"werror":%s,"message":)", selected);
    diag::json_cstring_append(b, d->msg);
    common::buffer_string_append(b, ",\"location\":");
    json_location_append(engine, b, d->loc);
    common::buffer_string_append(b, ",\"label\":");
    diag::json_cstring_append(b, d->label);
    common::buffer_string_append(b, ",\"help\":");
    diag::json_cstring_append(b, d->help);
    if (d->art) {
        common::buffer_string_append(b, ",\"art\":");
        diag::json_cstring_append(b, d->art);
    }
    common::buffer_string_append(b, ",\"spans\":[");
    for (uint32_t i = 0; i < d->nspan; i++) {
        const char *selected_2 = nullptr;
        if (i) {
            selected_2 = ",{\"start\":";
        } else {
            selected_2 = "{\"start\":";
        }
        common::buffer_string_append(b, selected_2);
        json_location_append(engine, b, d->span[i].b);
        common::buffer_string_append(b, ",\"end\":");
        json_location_append(engine, b, d->span[i].e);
        common::buffer_string_append(b, ",\"label\":");
        diag::json_cstring_append(b, d->span[i].label);
        common::buffer_string_append(b, "}");
    }
    common::buffer_string_append(b, "],\"fixits\":[");
    for (uint32_t i = 0; i < d->nfix; i++) {
        const char *selected_3 = nullptr;
        if (i) {
            selected_3 = ",{\"start\":";
        } else {
            selected_3 = "{\"start\":";
        }
        common::buffer_string_append(b, selected_3);
        json_location_append(engine, b, d->fix[i].b);
        common::buffer_string_append(b, ",\"end\":");
        json_location_append(engine, b, d->fix[i].e);
        common::buffer_string_append(b, ",\"text\":");
        diag::json_cstring_append(b, d->fix[i].s);
        common::buffer_format_append(
            b, R"(,"applicability":"%s"})",
            json_applicability_names[d->fix[i].app & 3]);
    }
    common::buffer_string_append(b, "],\"include_stack\":");
    json_include_stack_append(engine, b, d->loc);
    if (top) {
        common::Buffer r = {.p = nullptr};
        uint32_t fe = engine->last_file;

        common::buffer_string_append(b, ",\"children\":[");
        for (const diag::Record *k = d->kids; k; k = k->next) {
            json_record_append(engine, b, k, false);
            if (k->next)
                common::buffer_string_append(b, ",");
        }
        if (top == 2) {
            common::buffer_string_append(b, "]}");
            return;
        }
        common::buffer_string_append(b, "],\"rendered\":");
        /* the text as the text output prints it (in its style), with its include stack */
        engine->last_file = 0;
        bool color = engine->color;
        engine->color = 0;
        diag::record_render_plain(engine, &r, const_cast<diag::Record *>(d));
        engine->color = color;
        engine->last_file = fe;
        const char *selected_4 = nullptr;
        if (r.p) {
            selected_4 = r.p;
        } else {
            selected_4 = "";
        }
        diag::json_string_append(b, selected_4, r.n);
        free(r.p);
    }
    common::buffer_string_append(b, "}");
}

/* write the pending JSON record */
void json_record_flush(diag::Engine *engine)
{
    int fd = 0;
    if (engine->options->errfd) {
        fd = engine->options->errfd;
    } else {
        fd = 2;
    }
    common::Buffer b = {.p = nullptr};

    if (!engine->pending_structured)
        return;
    json_record_append(engine, &b, engine->pending_structured, true);
    common::buffer_string_append(&b, "\n");
    (void)port::file_write_all(fd, b.p, b.n);
    free(b.p);
    engine->pending_structured = nullptr;
}

/* ---------------- SARIF ---------------- */

/* ---------------- -fdiagnostics-add-output=html:file=F ---------------- */

/* text with the colour codes the vcc style writes, as HTML: escaped, each code a span */

} // namespace diag

} // extern "C++"
