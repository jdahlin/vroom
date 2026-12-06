/* JSON lines, and the record sink vccd reads. */
#include <array>
#include "common/attributes.h"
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

/*
 * vcc preprocessor: diagnostic records as JSON lines and SARIF 2.1
 * (PLAN-diag.md D3.1, D3.2).
 *
 * -fdiagnostics-format=json writes one record per line on stderr when it is
 * complete (its notes are children): id, level, flag, message, location,
 * label, spans, fix-its with their applicability, the include stack, and
 * "rendered", the record's text exactly as the text output would print it
 * (with its include stack), so a tool never renders.  A location carries the
 * presumed file, line and byte column as the text shows them, and the
 * physical path and byte offset, so bench/diag-render.py rebuilds the text
 * from the record and the source alone (test layer 5a).
 *
 * -fdiagnostics-format=sarif writes the TU's SARIF log on stderr at the end
 * instead of text; -fdiagnostics-add-output=sarif:file=F writes it to F as
 * well as the text.  Columns are Unicode code points (columnKind), regions
 * end exclusive, notes and secondary spans are relatedLocations, the include
 * chain is relatedLocations with an "isIncludedBy" relationship, fix-its are
 * fixes.  -fdiagnostics-add-output=html:file=F writes a standalone page of the
 * records as the vcc style shows them, in colour (PLAN-diag.md D8.4).  Only the
 * error path runs any of this.
 */

VPRIV void diag_json_string_append(common::Buffer *b, const char *s, size_t n)
{
    static const char hex[] = "0123456789abcdef";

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

VPRIV void diag_json_cstring_append(common::Buffer *b, const char *s)
{
    if (s)
        pp::diag_json_string_append(b, s, strlen(s));
    else
        common::buffer_string_append(b, "null");
}

static const auto diag_json_level_names = std::to_array<const char *const>(
    {"note", "remark", "warning", "error", "fatal error"});
static const auto diag_json_applicability_names =
    std::to_array<const char *const>(
        {"unspecified", "machine", "maybe", "placeholder"});

/* {"file", "line", "column", "path", "offset"}, {"file": null} outside any file, null for none */
static void diag_json_location_append(pp::Context *p, common::Buffer *b,
                                      uint32_t loc)
{
    const pp::FileEntry *e;
    const char *name;
    uint32_t nl, line, col;

    if (loc == UINT32_MAX) {
        common::buffer_string_append(b, "null");
        return;
    }
    if (!pp::location_is_valid(p, loc, &e) ||
        !pp::diag_location_presumed(p, loc, &name, &nl, &line, &col)) {
        common::buffer_string_append(b, "{\"file\":null}");
        return;
    }
    common::buffer_string_append(b, "{\"file\":");
    pp::diag_json_string_append(b, name, nl);
    common::buffer_format_append(b, R"(,"line":%u,"column":%u,"path":)", line,
                                 col);
    pp::diag_json_cstring_append(b, e->lex_file->path);
    common::buffer_format_append(b, ",\"offset\":%u}", loc - e->location_base);
}

/* the include stack of loc, outermost first: [{"file", "line"}] */
static void diag_json_include_stack_append(pp::Context *p, common::Buffer *b,
                                           uint32_t loc)
{
    const pp::FileEntry *chain[64], *e;
    int n = 0;

    common::buffer_string_append(b, "[");
    if (loc != UINT32_MAX && pp::location_is_valid(p, loc, &e))
        for (const pp::FileEntry *x = e; x && x->included_from && n < 64;
             x = pp::location_file_entry(p, x->included_from))
            chain[n++] = x;
    for (int i = n, first = 1; i-- > 0;) {
        const char *name;
        uint32_t nl, line, col;

        if (!pp::diag_location_presumed(p, chain[i]->included_from, &name, &nl,
                                        &line, &col))
            continue;
        const char *selected;
        if (first) {
            selected = "{\"file\":";
        } else {
            selected = ",{\"file\":";
        }
        common::buffer_string_append(b, selected);
        pp::diag_json_string_append(b, name, nl);
        common::buffer_format_append(b, ",\"line\":%u}", line);
        first = 0;
    }
    common::buffer_string_append(b, "]");
}

/* top: 0 a child, 1 a record, 2 a record without "rendered" (vccd's store) */
static void diag_json_record_append(pp::Context *p, common::Buffer *b,
                                    const pp::diag_record *d, int top)
{
    common::buffer_string_append(b, "{\"id\":");
    pp::diag_json_cstring_append(b, d->id);
    common::buffer_format_append(b, R"(,"level":"%s","flag":)",
                                 diag_json_level_names[d->level]);
    pp::diag_json_cstring_append(b, d->flag);
    const char *selected;
    if (d->werror) {
        selected = "true";
    } else {
        selected = "false";
    }
    common::buffer_format_append(b, R"(,"werror":%s,"message":)", selected);
    pp::diag_json_cstring_append(b, d->msg);
    common::buffer_string_append(b, ",\"location\":");
    diag_json_location_append(p, b, d->loc);
    common::buffer_string_append(b, ",\"label\":");
    pp::diag_json_cstring_append(b, d->label);
    common::buffer_string_append(b, ",\"help\":");
    pp::diag_json_cstring_append(b, d->help);
    if (d->art) {
        common::buffer_string_append(b, ",\"art\":");
        pp::diag_json_cstring_append(b, d->art);
    }
    common::buffer_string_append(b, ",\"spans\":[");
    for (uint32_t i = 0; i < d->nspan; i++) {
        const char *selected_2;
        if (i) {
            selected_2 = ",{\"start\":";
        } else {
            selected_2 = "{\"start\":";
        }
        common::buffer_string_append(b, selected_2);
        diag_json_location_append(p, b, d->span[i].b);
        common::buffer_string_append(b, ",\"end\":");
        diag_json_location_append(p, b, d->span[i].e);
        common::buffer_string_append(b, ",\"label\":");
        pp::diag_json_cstring_append(b, d->span[i].label);
        common::buffer_string_append(b, "}");
    }
    common::buffer_string_append(b, "],\"fixits\":[");
    for (uint32_t i = 0; i < d->nfix; i++) {
        const char *selected_3;
        if (i) {
            selected_3 = ",{\"start\":";
        } else {
            selected_3 = "{\"start\":";
        }
        common::buffer_string_append(b, selected_3);
        diag_json_location_append(p, b, d->fix[i].b);
        common::buffer_string_append(b, ",\"end\":");
        diag_json_location_append(p, b, d->fix[i].e);
        common::buffer_string_append(b, ",\"text\":");
        pp::diag_json_cstring_append(b, d->fix[i].s);
        common::buffer_format_append(
            b, R"(,"applicability":"%s"})",
            diag_json_applicability_names[d->fix[i].app & 3]);
    }
    common::buffer_string_append(b, "],\"include_stack\":");
    diag_json_include_stack_append(p, b, d->loc);
    if (top) {
        common::Buffer r = {.p = nullptr};
        uint32_t fe = p->diagnostic_last_file;

        common::buffer_string_append(b, ",\"children\":[");
        for (const pp::diag_record *k = d->kids; k; k = k->next) {
            diag_json_record_append(p, b, k, false);
            if (k->next)
                common::buffer_string_append(b, ",");
        }
        if (top == 2) {
            common::buffer_string_append(b, "]}");
            return;
        }
        common::buffer_string_append(b, "],\"rendered\":");
        /* the text as the text output prints it (in its style), with its include stack */
        p->diagnostic_last_file = 0;
        bool color = p->diagnostic_color;
        p->diagnostic_color = 0;
        pp::diag_record_render_plain(p, &r, VUNCONST(pp::diag_record *, d));
        p->diagnostic_color = color;
        p->diagnostic_last_file = fe;
        const char *selected_4;
        if (r.p) {
            selected_4 = r.p;
        } else {
            selected_4 = "";
        }
        pp::diag_json_string_append(b, selected_4, r.n);
        free(r.p);
    }
    common::buffer_string_append(b, "}");
}

/* write the pending JSON record */
VPRIV void diag_json_record_flush(pp::Context *p)
{
    int fd;
    if (p->options->errfd) {
        fd = p->options->errfd;
    } else {
        fd = 2;
    }
    common::Buffer b = {.p = nullptr};

    if (!p->diagnostic_pending_structured)
        return;
    diag_json_record_append(p, &b, p->diagnostic_pending_structured, true);
    common::buffer_string_append(&b, "\n");
    (void)!write(fd, b.p, b.n);
    free(b.p);
    p->diagnostic_pending_structured = nullptr;
}

/* ---------------- SARIF ---------------- */

VPRIV __attribute__((noinline, cold)) void
diag_sink_records_send(pp::Context *p)
{
    for (const pp::diag_record *d = p->diagnostic_head; d; d = d->next) {
        pp::diag_sink_record r = {.level = d->level, .flag = d->flag};
        const pp::FileEntry *e;
        const char *name;
        uint32_t nl;
        common::Buffer b = {.p = nullptr};

        if (d->loc != UINT32_MAX && pp::location_is_valid(p, d->loc, &e) &&
            pp::diag_location_presumed(p, d->loc, &name, &nl, &r.line, &r.col))
            r.path = e->lex_file->path;
        if (!p->options->dsink->nojson) {
            diag_json_record_append(p, &b, d, 2);
            if (b.p) {
                r.json = b.p;
            } else {
                r.json = "";
            }
            r.jlen = b.n;
        }
        p->options->dsink->record(p->options->dsink, &r);
        free(b.p);
    }
}

/* ---------------- -fdiagnostics-add-output=html:file=F ---------------- */

/* text with the colour codes the vcc style writes, as HTML: escaped, each code a span */

} // namespace pp
