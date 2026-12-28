/* The standalone HTML page of a TU's diagnostics. */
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

static void html_text_escape(common::Buffer *b, const char *s, size_t n)
{
    bool open = false, link = false;

    for (size_t i = 0; i < n; i++) {
        char ch = s[i];

        if (ch == '\033' && i + 4 < n &&
            !memcmp(s + i + 1, "]8;;", 4)) { /* OSC 8: a link */
            size_t j = i + 5, u = j;

            while (j < n && s[j] != '\033' && s[j] != '\007')
                j++;
            if (link)
                common::buffer_string_append(b, "</a>");
            link = j > u;
            if (link) {
                common::buffer_string_append(b, "<a href=\"");
                html_text_escape(b, s + u, j - u);
                common::buffer_string_append(b, "\">");
            }
            if (j < n && s[j] == '\033') {
                i = j + 1;
            } else {
                i = j;
            } /* (ESC \\ or BEL ends it) */
            continue;
        }
        if (ch == '\033' && i + 1 < n && s[i + 1] == '[') {
            size_t j = i + 2;
            bool bold = false;
            int col = 0;

            while (j < n && s[j] != 'm') {
                int v = 0;

                while (j < n && s[j] >= '0' && s[j] <= '9')
                    v = v * 10 + (s[j++] - '0');
                if (v == 1)
                    bold = true;
                else if (v >= 30 && v <= 37)
                    col = v;
                if (j < n && s[j] == ';')
                    j++;
            }
            if (link) /* (spans and links nest: a code ends a link) */
                common::buffer_string_append(b, "</a>"), link = false;
            if (open)
                common::buffer_string_append(b, "</span>");
            open = bold || col;
            if (open && col)
                common::buffer_format_append(b, "<span class=\"%sc%d\">",
                                             bold ? "b " : "", col);
            else if (open)
                common::buffer_string_append(b, "<span class=\"b\">");
            i = j;
            continue;
        }
        if (ch == '<')
            common::buffer_string_append(b, "&lt;");
        else if (ch == '>')
            common::buffer_string_append(b, "&gt;");
        else if (ch == '&')
            common::buffer_string_append(b, "&amp;");
        else
            common::buffer_append(b, &ch, 1);
    }
    if (link)
        common::buffer_string_append(b, "</a>");
    if (open)
        common::buffer_string_append(b, "</span>");
}

/* the TU's records as one standalone page: a summary, then each record as the vcc style
   shows it (source lines, labels, notes, help, diagrams), in colour */
void html_page_write(diag::Engine *engine, common::Buffer *b)
{
    unsigned ne = 0, nw = 0;
    const char *main = nullptr;
    if (engine->options->main) {
        main = engine->options->main;
    } else {
        main = "";
    }

    for (const diag::Record *d = engine->head; d; d = d->next)
        if (!d->dup)
            ne += d->level >= diag::LevelError,
                nw += d->level == diag::LevelWarning;
    common::buffer_string_append(
        b, "<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n"
           "<meta name=\"viewport\" content=\"width=device-width, "
           "initial-scale=1\">\n<title>vcc: ");
    html_text_escape(b, main, strlen(main));
    common::buffer_string_append(
        b,
        "</title>\n<style>\n"
        ":root{--bg:#fbfbfa;--fg:#1d1d1b;--mut:#6b6b66;--card:#fff;--line:#"
        "e4e3df;"
        "--err:#b42318;--warn:#a15c00;--note:#1f5fbf;--ok:#1a7f37;--mag:#"
        "8e3ba8}\n"
        "@media "
        "(prefers-color-scheme:dark){:root{--bg:#171716;--fg:#e8e7e3;--mut:#"
        "9a9993;"
        "--card:#20201e;--line:#34332f;--err:#ff7b72;--warn:#e3b341;--note:#"
        "79b8ff;--ok:#56d364;--mag:#d2a8ff}}\n"
        "body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.5 "
        "system-ui,sans-serif}\n"
        "main{max-width:72rem;margin:0 auto;padding:24px 16px}\n"
        "h1{font-size:1.25rem;margin:0 0 4px;word-break:break-all}\n"
        ".sum{color:var(--mut);margin:0 0 20px}\n"
        "section{background:var(--card);border:1px solid "
        "var(--line);border-left:4px solid var(--note);"
        "border-radius:6px;margin:0 0 14px;overflow-x:auto}\n"
        "section.error{border-left-color:var(--err)}section.warning{border-"
        "left-color:var(--warn)}\n"
        "a{color:inherit}\n"
        "pre{margin:0;padding:12px 14px;font:13px/1.45 "
        "ui-monospace,SFMono-Regular,Menlo,monospace}\n"
        ".b{font-weight:700}.c31{color:var(--err)}.c32{color:var(--ok)}.c33{"
        "color:var(--warn)}"
        ".c34{color:var(--note)}.c35{color:var(--mag)}.c36{color:var(--note)}\n"
        "</style></head><body><main>\n<h1>");
    html_text_escape(b, main, strlen(main));
    const char *selected = nullptr;
    if (ne == 1) {
        selected = "";
    } else {
        selected = "s";
    }
    const char *selected_2 = nullptr;
    if (nw == 1) {
        selected_2 = "";
    } else {
        selected_2 = "s";
    }
    common::buffer_format_append(
        b, "</h1>\n<p class=\"sum\">%u error%s, %u warning%s</p>\n", ne,
        selected, nw, selected_2);
    for (diag::Record *d = engine->head; d; d = d->next) {
        common::Buffer r = {.p = nullptr};

        if (d->dup)
            continue;
        diag::record_render_color(engine, &r, d);
        const char *selected_3 = nullptr;
        if (d->level >= diag::LevelError) {
            selected_3 = "error";
        } else if (d->level == diag::LevelWarning) {
            selected_3 = "warning";
        } else {
            selected_3 = "note";
        }
        common::buffer_format_append(b, "<section class=\"%s\"><pre>",
                                     selected_3);
        const char *selected_4 = nullptr;
        if (r.p) {
            selected_4 = r.p;
        } else {
            selected_4 = "";
        }
        html_text_escape(b, selected_4, r.n);
        common::buffer_string_append(b, "</pre></section>\n");
        free(r.p);
    }
    if (!engine->head)
        common::buffer_string_append(b, "<p>No diagnostics.</p>\n");
    common::buffer_string_append(b, "</main></body></html>\n");
}

} // namespace diag

} // extern "C++"
