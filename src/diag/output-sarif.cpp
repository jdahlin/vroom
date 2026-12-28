/* SARIF 2.1 output. */
module;

#include <array>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/path.h"
#include "port/fd.h"
#include "common/buffer.h"
#include "diag/diag.h"

module diag;

import :internal;

extern "C++" {

namespace diag
{

static void sarif_uri_path_append(common::Buffer *b, const char *s, size_t n)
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
static void sarif_artifact_append(common::Buffer *b, const char *name,
                                  size_t nl)
{
    common::Buffer u = {.p = nullptr};

    if (nl && port::path_is_absolute(name))
        common::buffer_string_append(&u, "file://");
    sarif_uri_path_append(&u, name, nl);
    common::buffer_string_append(b, "{\"uri\":");
    diag::json_string_append(b, u.p, u.n);
    if (!(nl && port::path_is_absolute(name)))
        common::buffer_string_append(b, R"(,"uriBaseId":"%SRCROOT%")");
    common::buffer_string_append(b, "}");
    free(u.p);
}

/* the presumed line and the code point column (1-based) of loc; column 0
   where the file's text is lost (lex::File::text_lost), so that there are
   no code points to count */
static bool sarif_position_find(diag::Engine *engine, uint32_t loc,
                                const char **name, uint32_t *nl, uint32_t *line,
                                uint32_t *ucol)
{
    diag::SourceFile e{};
    uint32_t col = 0, off = 0, ls = 0;

    if (loc == UINT32_MAX || !diag::location_is_valid(engine, loc, &e) ||
        !diag::location_presumed(engine, loc, name, nl, line, &col))
        return false;
    if (e.lex_file->text_lost) {
        *ucol = 0;
        return true;
    }
    off = loc - e.location_base;
    ls = off - (col - 1);
    *ucol = 1;
    for (uint32_t i = ls; i < off; i++)
        if ((static_cast<unsigned char>(e.lex_file->src[i]) & 0xc0) != 0x80)
            (*ucol)++;
    return true;
}

/* "physicalLocation" of [b, e) (e == b: the token at b) */
static bool sarif_physical_location_append(diag::Engine *engine,
                                           common::Buffer *b, uint32_t lb,
                                           uint32_t le)
{
    const char *name = nullptr, *n2 = nullptr;
    uint32_t nl = 0, l2n = 0, line = 0, col = 0, l2 = 0, c2 = 0;

    if (!sarif_position_find(engine, lb, &name, &nl, &line, &col))
        return false;
    if (le <= lb)
        le = engine->source->token_end(engine->source_context, lb);
    if (!sarif_position_find(engine, le, &n2, &l2n, &l2, &c2) || l2n != nl ||
        memcmp(n2, name, nl) || l2 < line)
        l2 = line, c2 = col + 1;
    common::buffer_string_append(b,
                                 R"("physicalLocation":{"artifactLocation":)");
    sarif_artifact_append(b, name, nl);
    if (!col || !c2) {
        /* (a region of whole lines) */
        common::buffer_format_append(
            b, R"(,"region":{"startLine":%u,"endLine":%u}})", line, l2);
        return true;
    }
    uint32_t selected = 0;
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

static void sarif_result_append(diag::Engine *engine, common::Buffer *b,
                                const diag::Record *d, const char *const *rules,
                                uint32_t nrules)
{
    uint32_t rule = 0, nrel = 0, id = 1;
    diag::SourceFile e{};
    uint32_t pe = d->loc;

    while (rule < nrules && strcmp(rules[rule], d->id ? d->id : "vcc_unknown"))
        rule++;
    common::buffer_string_append(b, "{\"ruleId\":");
    const char *selected = nullptr;
    if (d->id) {
        selected = d->id;
    } else {
        selected = "vcc_unknown";
    }
    diag::json_cstring_append(b, selected);
    const char *selected_2 = nullptr;
    if (d->level >= diag::LevelError) {
        selected_2 = "error";
    } else if (d->level == diag::LevelWarning) {
        selected_2 = "warning";
    } else {
        selected_2 = "note";
    }
    common::buffer_format_append(
        b, R"(,"ruleIndex":%u,"level":"%s","message":{"text":)", rule,
        selected_2);
    diag::json_cstring_append(b, d->msg);
    common::buffer_string_append(b, "}");
    /* the primary location: the span that holds loc, else the token at loc */
    for (uint32_t i = 0; i < d->nspan; i++)
        if (d->span[i].b <= d->loc && d->loc < d->span[i].e)
            pe = d->span[i].e;
    if (d->loc != UINT32_MAX && diag::location_is_valid(engine, d->loc, &e)) {
        common::Buffer m = {.p = nullptr};
        int nchain = 0;

        if (!sarif_physical_location_append(engine, &m, d->loc, pe))
            goto noloc;
        common::buffer_string_append(b, R"(,"locations":[{"id":0,)");
        common::buffer_append(b, m.p, m.n);
        free(m.p);
        if (d->label) {
            common::buffer_string_append(b, R"(,"message":{"text":)");
            diag::json_cstring_append(b, d->label);
            common::buffer_string_append(b, "}");
        }
        std::array<uint32_t, diag::include_chain_max> chain{};
        nchain = diag::include_chain(engine, e, chain.data());
        if (nchain) {
            common::buffer_string_append(b, ",\"relationships\":[{\"target\":1,"
                                            "\"kinds\":[\"isIncludedBy\"]}]");
        }
        common::buffer_string_append(b, "}]");
        /* related: the include chain (each included by the next), spans, notes */
        common::buffer_string_append(b, ",\"relatedLocations\":[");
        for (int i = 0; i < nchain; i++) {
            uint32_t at = chain[static_cast<size_t>(i)];

            common::buffer_format_append(b, "%s{\"id\":%u,", nrel++ ? "," : "",
                                         id);
            sarif_physical_location_append(engine, b, at, at);
            common::buffer_string_append(
                b, R"(,"message":{"text":"included from here"})");
            if (i + 1 < nchain)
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
            if (!sarif_physical_location_append(engine, &s, d->span[i].b,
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
                diag::json_cstring_append(b, d->span[i].label);
                common::buffer_string_append(b, "}");
            }
            common::buffer_string_append(b, "}");
        }
        for (const diag::Record *k = d->kids; k; k = k->next) {
            common::Buffer s = {.p = nullptr};

            common::buffer_format_append(b, "%s{\"id\":%u,", nrel++ ? "," : "",
                                         id++);
            if (sarif_physical_location_append(engine, &s, k->loc, k->loc)) {
                common::buffer_append(b, s.p, s.n);
                common::buffer_string_append(b, ",");
            }
            free(s.p);
            common::buffer_string_append(b, R"("message":{"text":)");
            diag::json_cstring_append(b, k->msg);
            common::buffer_string_append(b, "}}");
        }
        common::buffer_string_append(b, "]");
    }
noloc:
    {
        /* ("fixes" only with a change to give: a position not found, or in
           a file whose text is lost, gives none) */
        uint32_t n = 0;
        for (uint32_t i = 0; i < d->nfix; i++) {
            const char *name = nullptr;
            uint32_t nl = 0, line = 0, col = 0, l2 = 0, c2 = 0;

            if (!sarif_position_find(engine, d->fix[i].b, &name, &nl, &line,
                                     &col))
                continue;
            if (!sarif_position_find(engine, d->fix[i].e, &name, &nl, &l2, &c2))
                l2 = line, c2 = col;
            /* (no fix for text that is lost) */
            if (!col || !c2)
                continue;
            if (n == 0)
                common::buffer_string_append(
                    b, R"(,"fixes":[{"artifactChanges":[{"artifactLocation":)");
            else
                common::buffer_string_append(b, R"(,{"artifactLocation":)");
            n++;
            sarif_artifact_append(b, name, nl);
            common::buffer_format_append(
                b,
                ",\"replacements\":[{\"deletedRegion\":{"
                "\"startLine\":%u,\"startColumn\":%u,"
                "\"endLine\":%u,\"endColumn\":%u},"
                "\"insertedContent\":{\"text\":",
                line, col, l2, c2);
            diag::json_cstring_append(b, d->fix[i].s);
            common::buffer_string_append(b, "}}]}");
        }
        if (n != 0)
            common::buffer_string_append(b, "]}]");
    }
    common::buffer_string_append(b, R"(,"properties":{"vcc/help":)");
    diag::json_cstring_append(b, d->help);
    if (d->art) {
        common::buffer_string_append(b, ",\"vcc/art\":");
        diag::json_cstring_append(b, d->art);
    }
    common::buffer_string_append(b, ",\"vcc/flag\":");
    diag::json_cstring_append(b, d->flag);
    const char *selected_3 = nullptr;
    if (d->werror) {
        selected_3 = "true";
    } else {
        selected_3 = "false";
    }
    common::buffer_format_append(b, ",\"vcc/werror\":%s}}", selected_3);
}

void sarif_log_write(diag::Engine *engine, common::Buffer *b)
{
    std::array<const char *, 512> rules;
    uint32_t nr = 0;

    for (const diag::Record *d = engine->head; d; d = d->next) {
        const char *id = nullptr;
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
        const char *selected = nullptr;
        if (i) {
            selected = ",{\"id\":";
        } else {
            selected = "{\"id\":";
        }
        common::buffer_string_append(b, selected);
        diag::json_cstring_append(b, rules[i]);
        common::buffer_string_append(b, "}");
    }
    common::buffer_string_append(
        b, "]}},\"columnKind\":\"unicodeCodePoints\","
           "\"originalUriBaseIds\":{\"%SRCROOT%\":{\"uri\":");
    {
        common::Buffer u = {.p = nullptr};
        const char *cwd = nullptr;
        if (engine->options->cwd) {
            cwd = engine->options->cwd;
        } else {
            cwd = ".";
        }

        common::buffer_string_append(&u, "file://");
        sarif_uri_path_append(&u, cwd, strlen(cwd));
        if (!u.n || u.p[u.n - 1] != '/')
            common::buffer_string_append(&u, "/");
        diag::json_string_append(b, u.p, u.n);
        free(u.p);
    }
    const char *selected_2 = nullptr;
    if (engine->error_count) {
        selected_2 = "false";
    } else {
        selected_2 = "true";
    }
    common::buffer_format_append(
        b, R"(}},"invocations":[{"executionSuccessful":%s,"arguments":[)",
        selected_2);
    for (int i = 0; i < engine->options->argc; i++) {
        if (i)
            common::buffer_string_append(b, ",");
        diag::json_cstring_append(b, engine->options->argv[i]);
    }
    common::buffer_string_append(b, "]}],\"results\":[");
    for (const diag::Record *d = engine->head; d; d = d->next) {
        sarif_result_append(engine, b, d, rules.data(), nr);
        if (d->next)
            common::buffer_string_append(b, ",");
    }
    common::buffer_string_append(b, "]}]}\n");
}

} // namespace diag

} // extern "C++"
