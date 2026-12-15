/* SARIF 2.1 output. */
#include "port/path.h"
#include <array>
#include "../frontend/pp/pp-internal.h"
#include "common/buffer.h"
#include <ctype.h>
#include <errno.h>

namespace pp
{

static void diag_sarif_uri_path_append(common::Buffer *b, const char *s,
                                       size_t n)
{
    static constexpr char hex[] = "0123456789ABCDEF";

    if (n >= 2 && s[1] == ':' &&
        port::path_is_absolute(s)) { /* C:/dir: file:///C:/dir (RFC 8089) */
        common::buffer_append(b, "/", 1);
        common::buffer_append(b, s, 2);
        s += 2;
        n -= 2;
    }
    for (size_t i = 0; i < n; i++) {
        auto c = static_cast<unsigned char>(s[i]);

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || strchr("-._~/", c))
            common::buffer_append(b, &s[i], 1);
        else {
            char e[3] = {'%', hex[c >> 4], hex[c & 15]};

            common::buffer_append(b, e, 3);
        }
    }
}

/* {"uri": ...} (absolute: file://; relative: against %SRCROOT%, the working directory) */
static void diag_sarif_artifact_append(common::Buffer *b, const char *name,
                                       size_t nl)
{
    common::Buffer u = {.p = nullptr};

    if (nl && port::path_is_absolute(name))
        common::buffer_string_append(&u, "file://");
    diag_sarif_uri_path_append(&u, name, nl);
    common::buffer_string_append(b, "{\"uri\":");
    pp::diag_json_string_append(b, u.p, u.n);
    if (!(nl && port::path_is_absolute(name)))
        common::buffer_string_append(b, R"(,"uriBaseId":"%SRCROOT%")");
    common::buffer_string_append(b, "}");
    free(u.p);
}

/* the presumed line and the code point column (1-based) of loc */
static bool diag_sarif_position_find(pp::Context *p, uint32_t loc,
                                     const char **name, uint32_t *nl,
                                     uint32_t *line, uint32_t *ucol)
{
    const pp::FileEntry *e;
    uint32_t col, off, ls;

    if (loc == UINT32_MAX || !pp::location_is_valid(p, loc, &e) ||
        !pp::diag_location_presumed(p, loc, name, nl, line, &col))
        return false;
    off = loc - e->location_base;
    ls = off - (col - 1);
    *ucol = 1;
    for (uint32_t i = ls; i < off; i++)
        if ((static_cast<unsigned char>(e->lex_file->src[i]) & 0xc0) != 0x80)
            (*ucol)++;
    return true;
}

/* "physicalLocation" of [b, e) (e == b: the token at b) */
static bool diag_sarif_physical_location_append(pp::Context *p,
                                                common::Buffer *b, uint32_t lb,
                                                uint32_t le)
{
    const char *name, *n2;
    uint32_t nl, l2n, line, col, l2, c2;

    if (!diag_sarif_position_find(p, lb, &name, &nl, &line, &col))
        return false;
    if (le <= lb)
        le = pp::token_end_find(p, lb);
    if (!diag_sarif_position_find(p, le, &n2, &l2n, &l2, &c2) || l2n != nl ||
        memcmp(n2, name, nl) || l2 < line)
        l2 = line, c2 = col + 1;
    common::buffer_string_append(b,
                                 R"("physicalLocation":{"artifactLocation":)");
    diag_sarif_artifact_append(b, name, nl);
    uint32_t selected;
    if (c2 > col || l2 > line) {
        selected = c2;
    } else {
        selected = col + 1;
    }
    common::buffer_format_append(
        b,
        ",\"region\":{\"startLine\":%u,\"startColumn\":%u,"
        "\"endLine\":%u,\"endColumn\":%u}}",
        line, col, l2, selected);
    return true;
}

static void diag_sarif_result_append(pp::Context *p, common::Buffer *b,
                                     const pp::DiagRecord *d,
                                     const char *const *rules, uint32_t nrules)
{
    uint32_t rule = 0, nrel = 0, id = 1;
    const pp::FileEntry *e;
    uint32_t pe = d->loc;

    while (rule < nrules && strcmp(rules[rule], d->id ? d->id : "vcc_unknown"))
        rule++;
    common::buffer_string_append(b, "{\"ruleId\":");
    const char *selected;
    if (d->id) {
        selected = d->id;
    } else {
        selected = "vcc_unknown";
    }
    pp::diag_json_cstring_append(b, selected);
    const char *selected_2;
    if (d->level >= pp::DiagLevelError) {
        selected_2 = "error";
    } else if (d->level == pp::DiagLevelWarning) {
        selected_2 = "warning";
    } else {
        selected_2 = "note";
    }
    common::buffer_format_append(
        b, R"(,"ruleIndex":%u,"level":"%s","message":{"text":)", rule,
        selected_2);
    pp::diag_json_cstring_append(b, d->msg);
    common::buffer_string_append(b, "}");
    /* the primary location: the span that holds loc, else the token at loc */
    for (uint32_t i = 0; i < d->nspan; i++)
        if (d->span[i].b <= d->loc && d->loc < d->span[i].e)
            pe = d->span[i].e;
    if (d->loc != UINT32_MAX && pp::location_is_valid(p, d->loc, &e)) {
        common::Buffer m = {.p = nullptr};
        int nchain = 0;

        if (!diag_sarif_physical_location_append(p, &m, d->loc, pe))
            goto noloc;
        common::buffer_string_append(b, R"(,"locations":[{"id":0,)");
        common::buffer_append(b, m.p, m.n);
        free(m.p);
        if (d->label) {
            common::buffer_string_append(b, R"(,"message":{"text":)");
            pp::diag_json_cstring_append(b, d->label);
            common::buffer_string_append(b, "}");
        }
        for (const pp::FileEntry *x = e; x && x->included_from && nchain < 64;
             x = pp::location_file_entry(p, x->included_from))
            nchain++;
        if (nchain) {
            common::buffer_string_append(b, ",\"relationships\":[{\"target\":1,"
                                            "\"kinds\":[\"isIncludedBy\"]}]");
        }
        common::buffer_string_append(b, "}]");
        /* related: the include chain (each included by the next), spans, notes */
        common::buffer_string_append(b, ",\"relatedLocations\":[");
        nchain = 0;
        for (const pp::FileEntry *x = e; x && x->included_from && nchain < 64;
             x = pp::location_file_entry(p, x->included_from), nchain++) {
            const pp::FileEntry *up =
                pp::location_file_entry(p, x->included_from);

            common::buffer_format_append(b, "%s{\"id\":%u,", nrel++ ? "," : "",
                                         id);
            diag_sarif_physical_location_append(p, b, x->included_from,
                                                x->included_from);
            common::buffer_string_append(
                b, R"(,"message":{"text":"included from here"})");
            if (up && up->included_from)
                common::buffer_format_append(
                    b,
                    ",\"relationships\":[{\"target\":%u,"
                    "\"kinds\":[\"isIncludedBy\"]}]",
                    id + 1);
            common::buffer_string_append(b, "}");
            id++;
        }
        for (uint32_t i = 0; i < d->nspan; i++) {
            common::Buffer s = {.p = nullptr};

            if (d->span[i].b <= d->loc && d->loc < d->span[i].e &&
                !d->span[i].label)
                continue; /* the primary location's own range */
            if (!diag_sarif_physical_location_append(p, &s, d->span[i].b,
                                                     d->span[i].e)) {
                free(s.p);
                continue;
            }
            common::buffer_format_append(b, "%s{\"id\":%u,", nrel++ ? "," : "",
                                         id++);
            common::buffer_append(b, s.p, s.n);
            free(s.p);
            if (d->span[i].label) {
                common::buffer_string_append(b, R"(,"message":{"text":)");
                pp::diag_json_cstring_append(b, d->span[i].label);
                common::buffer_string_append(b, "}");
            }
            common::buffer_string_append(b, "}");
        }
        for (const pp::DiagRecord *k = d->kids; k; k = k->next) {
            common::Buffer s = {.p = nullptr};

            common::buffer_format_append(b, "%s{\"id\":%u,", nrel++ ? "," : "",
                                         id++);
            if (diag_sarif_physical_location_append(p, &s, k->loc, k->loc)) {
                common::buffer_append(b, s.p, s.n);
                common::buffer_string_append(b, ",");
            }
            free(s.p);
            common::buffer_string_append(b, R"("message":{"text":)");
            pp::diag_json_cstring_append(b, k->msg);
            common::buffer_string_append(b, "}}");
        }
        common::buffer_string_append(b, "]");
    }
noloc:
    if (d->nfix) {
        common::buffer_string_append(b, R"(,"fixes":[{"artifactChanges":[)");
        for (uint32_t i = 0, n = 0; i < d->nfix; i++) {
            const char *name;
            uint32_t nl, line, col, l2, c2;

            if (!diag_sarif_position_find(p, d->fix[i].b, &name, &nl, &line,
                                          &col))
                continue;
            if (!diag_sarif_position_find(p, d->fix[i].e, &name, &nl, &l2, &c2))
                l2 = line, c2 = col;
            common::buffer_string_append(b, n++ ? ",{\"artifactLocation\":"
                                                : "{\"artifactLocation\":");
            diag_sarif_artifact_append(b, name, nl);
            common::buffer_format_append(
                b,
                ",\"replacements\":[{\"deletedRegion\":{"
                "\"startLine\":%u,\"startColumn\":%u,"
                "\"endLine\":%u,\"endColumn\":%u},"
                "\"insertedContent\":{\"text\":",
                line, col, l2, c2);
            pp::diag_json_cstring_append(b, d->fix[i].s);
            common::buffer_string_append(b, "}}]}");
        }
        common::buffer_string_append(b, "]}]");
    }
    common::buffer_string_append(b, R"(,"properties":{"vcc/help":)");
    pp::diag_json_cstring_append(b, d->help);
    if (d->art) {
        common::buffer_string_append(b, ",\"vcc/art\":");
        pp::diag_json_cstring_append(b, d->art);
    }
    common::buffer_string_append(b, ",\"vcc/flag\":");
    pp::diag_json_cstring_append(b, d->flag);
    const char *selected_3;
    if (d->werror) {
        selected_3 = "true";
    } else {
        selected_3 = "false";
    }
    common::buffer_format_append(b, ",\"vcc/werror\":%s}}", selected_3);
}

VPRIV void diag_sarif_log_write(pp::Context *p, common::Buffer *b)
{
    std::array<const char *, 512> rules;
    uint32_t nr = 0;

    for (const pp::DiagRecord *d = p->diagnostic_head; d; d = d->next) {
        const char *id;
        if (d->id) {
            id = d->id;
        } else {
            id = "vcc_unknown";
        }
        uint32_t i = 0;

        while (i < nr && strcmp(rules[i], id))
            i++;
        if (i == nr && nr < 512)
            rules[nr++] = id;
    }
    common::buffer_string_append(
        b, "{\"$schema\":\"https://json.schemastore.org/"
           "sarif-2.1.0.json\",\"version\":\"2.1.0\",\"runs\":[{"
           "\"tool\":{\"driver\":{\"name\":\"vcc\",\"rules\":[");
    for (uint32_t i = 0; i < nr; i++) {
        const char *selected;
        if (i) {
            selected = ",{\"id\":";
        } else {
            selected = "{\"id\":";
        }
        common::buffer_string_append(b, selected);
        pp::diag_json_cstring_append(b, rules[i]);
        common::buffer_string_append(b, "}");
    }
    common::buffer_string_append(
        b, "]}},\"columnKind\":\"unicodeCodePoints\","
           "\"originalUriBaseIds\":{\"%SRCROOT%\":{\"uri\":");
    {
        common::Buffer u = {.p = nullptr};
        const char *cwd;
        if (p->options->cwd) {
            cwd = p->options->cwd;
        } else {
            cwd = ".";
        }

        common::buffer_string_append(&u, "file://");
        diag_sarif_uri_path_append(&u, cwd, strlen(cwd));
        if (!u.n || u.p[u.n - 1] != '/')
            common::buffer_string_append(&u, "/");
        pp::diag_json_string_append(b, u.p, u.n);
        free(u.p);
    }
    const char *selected_2;
    if (p->error_count) {
        selected_2 = "false";
    } else {
        selected_2 = "true";
    }
    common::buffer_format_append(
        b, R"(}},"invocations":[{"executionSuccessful":%s,"arguments":[)",
        selected_2);
    for (int i = 0; i < p->options->argc; i++) {
        if (i)
            common::buffer_string_append(b, ",");
        pp::diag_json_cstring_append(b, p->options->argv[i]);
    }
    common::buffer_string_append(b, "]}],\"results\":[");
    for (const pp::DiagRecord *d = p->diagnostic_head; d; d = d->next) {
        diag_sarif_result_append(p, b, d, rules.data(), nr);
        if (d->next)
            common::buffer_string_append(b, ",");
    }
    common::buffer_string_append(b, "]}]}\n");
}

} // namespace pp
