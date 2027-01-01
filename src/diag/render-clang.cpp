/* Clang's text style: colours, include stack, snippet and the text of a record. */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module diag;

import :internal;

extern "C++" {

namespace diag
{

void text_char_repeat(common::Buffer *b, char c, int n)
{
    while (n-- > 0)
        common::buffer_append(b, &c, 1);
}

/* clang's colours (TextDiagnostic.cpp) */
static constexpr const char *COLOR_RESET = "\033[0m";
static constexpr const char *COLOR_BOLD = "\033[1m";
static constexpr const char *COLOR_RESET_BOLD = "\033[0m\033[1m";
static constexpr const char *COLOR_CARET = "\033[0;1;32m"; /* bold green */
static constexpr const char *COLOR_FIXIT = "\033[0;32m";   /* green */
static const char *dcolor(const char *what)
{
    switch (what[0]) {
    case 'e':
    case 'f':
        return "\033[0;1;31m"; /* bold red */
    case 'w':
        return "\033[0;1;35m"; /* bold magenta */
    case 'r':
        return "\033[0;1;34m"; /* remark: bold blue */
    default:
        return "\033[0;1;30m"; /* note: bold black */
    }
}

/* "In file included from" for each level of loc's include stack, outermost first */
static void include_stack_render(diag::Engine *engine, common::Buffer *b,
                                 const diag::SourceFile &e)
{
    std::array<uint32_t, diag::include_chain_max> chain{};

    for (int i = diag::include_chain(engine, e, chain.data()); i-- > 0;) {
        const char *name = nullptr;
        uint32_t nl = 0, line = 0, col = 0;

        if (engine->options->diag_nolocation)
            common::buffer_string_append(b, "In included file:\n");
        else if (diag::location_presumed(engine, chain[static_cast<size_t>(i)],
                                         &name, &nl, &line, &col))
            common::buffer_format_append(b, "In file included from %.*s:%u:\n",
                                         static_cast<int>(nl), name, line);
    }
}

/* an insertion at x widens clang's caret line: no blank on either side of x */
bool snippet_is_padded_at(const char *s, uint32_t ls, uint32_t le, uint32_t x)
{
    return (x == ls || (s[x - 1] != ' ' && s[x - 1] != '\t')) &&
           (x >= le || (s[x] != ' ' && s[x] != '\t'));
}

/* line start of offset o (in s) */
static uint32_t snippet_line_start(const char *s, uint32_t o)
{
    while (o > 0 && s[o - 1] != '\n')
        o--;
    return o;
}

/* in front of what is under a source line */
static void clang_gutter_render(const diag::Engine *engine, common::Buffer *b,
                                uint32_t width)
{
    if (engine->options->diag_nolinenumbers)
        return;
    diag::text_char_repeat(b, ' ', static_cast<int>(width) + 2);
    common::buffer_string_append(b, "| ");
}

/* one source line [ls, le) with its marker line: ~ under the ranges' parts on it, ^ at off if
   caret; the marker line only when it has a mark (clang) */
static void snippet_line_render(diag::Engine *engine, common::Buffer *b,
                                const diag::SourceFile *e,
                                const diag::Record *d, uint32_t ls, uint32_t le,
                                uint32_t line, uint32_t width, bool caret,
                                uint32_t off, common::Buffer *cl)
{
    const char *s = e->lex_file->src;
    std::array<char, 16> num;
    auto nd =
        static_cast<uint32_t>(snprintf(num.data(), sizeof(num), "%u", line));

    if (!engine->options->diag_nolinenumbers) {
        diag::text_char_repeat(b, ' ', static_cast<int>(width - nd + 1));
        common::buffer_string_append(b, num.data());
        common::buffer_string_append(b, " | ");
    }
    uint8_t *color = diag::source_line_colors(engine, e, ls, le);
    for (uint32_t i = ls, col = 0; i < le; i++) {
        diag::source_color_switch(b, color, i - ls, le - ls);
        if (s[i] == '\t') {
            uint32_t to = (col / 8 + 1) * 8;

            diag::text_char_repeat(b, ' ', static_cast<int>(to - col));
            col = to;
        } else {
            common::buffer_append(b, s + i, 1);
            if ((static_cast<unsigned char>(s[i]) & 0xc0) != 0x80)
                col++;
        }
    }
    diag::source_color_switch(b, color, le - ls, le - ls);
    free(color);
    common::buffer_string_append(b, "\n");
    {
        uint32_t lw = diag::columns_width(s, ls, le, 0) + 1,
                 ccol = caret ? diag::columns_width(s, ls, off, 0) : UINT32_MAX;
        char *m = static_cast<char *>(calloc(lw + 1, 1));

        memset(m, ' ', lw);
        for (uint32_t i = 0; i < d->nspan; i++) {
            uint32_t rb = d->span[i].b, re = d->span[i].e;

            if (rb < e->location_base || re < rb ||
                d->span[i].label) /* (a label: vcc's style only) */
                continue;
            rb -= e->location_base, re -= e->location_base;
            if (re <= ls || rb >= le || (re == ls && rb < ls))
                continue;
            rb = std::max(rb, ls);
            re = std::min(re, le);
            /* clang highlights from the first to the last non-blank column */
            while (rb < re && (s[rb] == ' ' || s[rb] == '\t'))
                rb++;
            while (re > rb && (s[re - 1] == ' ' || s[re - 1] == '\t'))
                re--;
            for (uint32_t c0 = diag::columns_width(s, ls, rb, 0),
                          c1 = diag::columns_width(s, ls, re, 0);
                 c0 < c1 && c0 < lw; c0++)
                m[c0] = '~';
        }
        /* clang: a fix-it's replaced range is highlighted too, without its blanks at either end */
        for (uint32_t i = 0; i < d->nfix; i++) {
            uint32_t rb = d->fix[i].b, re = d->fix[i].e;

            if (rb < e->location_base || re <= rb)
                continue;
            rb -= e->location_base, re -= e->location_base;
            if (rb < ls || rb >= le)
                continue;
            re = std::min(re, le);
            while (rb < re && (s[rb] == ' ' || s[rb] == '\t'))
                rb++;
            while (re > rb && (s[re - 1] == ' ' || s[re - 1] == '\t'))
                re--;
            for (uint32_t c0 = diag::columns_width(s, ls, rb, 0),
                          c1 = diag::columns_width(s, ls, re, 0);
                 c0 < c1 && c0 < lw; c0++)
                if (m[c0] == ' ')
                    m[c0] = '~';
        }
        if (ccol < lw)
            m[ccol] = '^';
        {
            uint32_t n = lw;

            while (n > 0 && m[n - 1] == ' ')
                n--;
            cl->n = 0;
            common::buffer_append(cl, m, n);
            /* clang highlights an insertion's empty range too: the caret line reaches its
			   column unless a blank is next to it (highlightRange trims blanks) */
            for (uint32_t i = 0; caret && i < diag::fixits_drawn(engine, d);
                 i++) {
                uint32_t fb = d->fix[i].b, c0 = 0;

                if (fb < e->location_base || fb - e->location_base < ls ||
                    fb - e->location_base > le || !*d->fix[i].s ||
                    d->fix[i].e != fb ||
                    !diag::snippet_is_padded_at(s, ls, le,
                                                fb - e->location_base))
                    continue;
                c0 = diag::columns_width(s, ls, fb - e->location_base, 0);
                if (c0 > cl->n)
                    diag::text_char_repeat(cl, ' ',
                                           static_cast<int>(c0 - cl->n));
            }
        }
        free(m);
    }
    if (cl->n) {
        clang_gutter_render(engine, b, width);
        if (engine->color)
            common::buffer_string_append(b, COLOR_CARET);
        common::buffer_append(b, cl->p, cl->n);
        if (engine->color)
            common::buffer_string_append(b, COLOR_RESET);
        common::buffer_string_append(b, "\n");
    }
}

static void snippet_render(diag::Engine *engine, common::Buffer *b,
                           const diag::SourceFile *e, const diag::Record *d)
{
    const char *s = e->lex_file->src;
    uint32_t off = d->loc - e->location_base, size = e->lex_file->size, ls = 0,
             le = 0, line = 0, width = 0, nd = 0;
    std::array<char, 16> num;
    common::Buffer cl = {.p = nullptr}, fl = {.p = nullptr};
    bool anyfix = false;
    uint32_t
        l0 = 0,
        l1 = 0; /* the lines shown (clang: grown to the ranges, at most 16) */

    for (ls = off; ls > 0 && s[ls - 1] != '\n'; ls--)
        ;
    for (le = off; le < size && s[le] != '\n'; le++)
        ;
    if (le > ls && s[le - 1] == '\r')
        le--;
    line = diag::location_line(engine, d->loc);
    nd = static_cast<uint32_t>(
        snprintf(num.data(), sizeof(num), "%u", line + 16));
    if (nd > 4) {
        width = nd;
    } else {
        width = 4;
    }
    l0 = l1 = line;
    for (uint32_t i = 0; i < d->nspan; i++) {
        uint32_t rb = d->span[i].b, re = d->span[i].e, a = 0, z = 0;

        if (rb < e->location_base || re < rb || re - e->location_base > size ||
            d->span[i].label) /* (a label: not a clang range) */
            continue;
        a = diag::location_line(engine, rb);
        uint32_t selected = 0;
        if (re > rb && s[re - e->location_base - 1] == '\n') {
            selected = re - 1;
        } else {
            selected = re;
        }
        z = diag::location_line(engine, selected);
        /* clang's maybeAddRange (MaxLines 16) */
        {
            uint32_t mn = a < l0 ? a : l0, mx = z > l1 ? z : l1;

            if (mx - mn + 1 <= 16)
                l0 = mn, l1 = mx;
        }
    }
    {
        /* walk back from the caret line to l0, then print l0 .. l1 */
        uint32_t st = ls;

        for (uint32_t k = line; k > l0 && st > 0; k--)
            st = snippet_line_start(s, st - 1);
        for (uint32_t k = l0; k <= l1 && st <= size; k++) {
            uint32_t en = st;

            while (en < size && s[en] != '\n')
                en++;
            uint32_t ee = 0;
            if (en > st && s[en - 1] == '\r') {
                ee = en - 1;
            } else {
                ee = en;
            }

            snippet_line_render(engine, b, e, d, st, ee, k, width, k == line,
                                off, &cl);
            if (k == line && d->nfix && !engine->options->diag_nofixits)
                goto fixits;
        after_fix:
            if (en >= size)
                break;
            st = en + 1;
            continue;
        fixits:
            /* fix-it hints on this line */
            for (uint32_t i = 0; i < d->nfix; i++) {
                uint32_t fb = d->fix[i].b;
                uint32_t c0 = 0, have = 0;

                if (fb < e->location_base || fb - e->location_base < ls ||
                    fb - e->location_base > le ||
                    !*d->fix[i].s) /* a removal: no text line */
                    continue;
                c0 = diag::columns_width(s, ls, fb - e->location_base, 0);
                have = static_cast<uint32_t>(fl.n);
                c0 = std::max(c0, have);
                diag::text_char_repeat(&fl, ' ', static_cast<int>(c0 - have));
                common::buffer_string_append(&fl, d->fix[i].s);
                anyfix = true;
            }
            if (anyfix) {
                clang_gutter_render(engine, b, width);
                if (engine->color)
                    common::buffer_string_append(b, COLOR_FIXIT);
                common::buffer_append(b, fl.p, fl.n);
                if (engine->color)
                    common::buffer_string_append(b, COLOR_RESET);
                common::buffer_string_append(b, "\n");
            }
            goto after_fix;
        }
    }
    free(cl.p);
    free(fl.p);
}

/* a record's first line (clang's, in every style); true and *file when it has a source line */
bool head_render(diag::Engine *engine, common::Buffer *b, const diag::Record *d,
                 diag::SourceFile *file)
{
    const char *name = nullptr, *what = diag::level_name(d->level);
    uint32_t nl = 0, line = 0, col = 0;
    diag::SourceFile e = {};
    bool has = d->loc != UINT32_MAX &&
               diag::location_is_valid(engine, d->loc,
                                       &e); /* UINT32_MAX: no location */
    bool note = d->level == diag::LevelNote;

    if (has && !note && e.index + 1 != engine->last_file)
        diag::include_stack_render(engine, b, e);
    if (has && !note)
        engine->last_file = e.index + 1;
    if (engine->color)
        common::buffer_string_append(b, COLOR_BOLD);
    if (engine->options->diag_nolocation || d->loc == UINT32_MAX)
        ; /* "fatal error: too many errors emitted" has no location */
    else if (has &&
             diag::location_presumed(engine, d->loc, &name, &nl, &line, &col)) {
        common::buffer_format_append(b, "%.*s:%u:", static_cast<int>(nl), name,
                                     line);
        if (!engine->options->diag_nocolumn)
            common::buffer_format_append(b, "%u:", col);
        common::buffer_string_append(b, " ");
    } else if (!has)
        common::buffer_string_append(b, "vcc: ");
    if (engine->color)
        common::buffer_string_append(b, dcolor(what));
    common::buffer_string_append(b, what);
    common::buffer_string_append(b, ": ");
    if (engine->color)
        common::buffer_string_append(b, note ? COLOR_RESET : COLOR_RESET_BOLD);
    if (engine->color && engine->options->diag_style != diag::StyleClang)
        diag::type_diff_render(b, d, note ? COLOR_RESET : COLOR_RESET_BOLD);
    else
        common::buffer_string_append(b, d->msg);
    if (engine->options->diag_noflag) {
    } else if (d->flag &&
               engine->color) /* OSC 8: the flag links to clang's reference */
        common::buffer_format_append(
            b,
            " [%s\033]8;;https://clang.llvm.org/doc/"
            "DiagnosticsReference.html#w%s\033\\-W%s\033]8;;\033\\]",
            d->werror ? "-Werror," : "", d->flag, d->flag);
    else if (d->flag)
        common::buffer_format_append(b, " [%s-W%s]",
                                     d->werror ? "-Werror," : "", d->flag);
    else if (d->werror)
        common::buffer_string_append(b, " [-Werror]");
    if (engine->options->diag_show_id) {
        const char *docs =
            getenv("VCC_DIAG_DOCS"); /* where `vcc --explain` pages are (D6) */
        const char *id = nullptr;
        if (d->id) {
            id = d->id;
        } else {
            id = "vcc_unknown";
        }

        if (engine->color && docs && *docs)
            common::buffer_format_append(
                b, " [\033]8;;%s/%s.md\033\\%s\033]8;;\033\\]", docs, id, id);
        else
            common::buffer_format_append(b, " [%s]", id);
    }
    if (engine->track)
        diag::report_site_text(b, d->track);
    if (engine->color)
        common::buffer_string_append(b, COLOR_RESET);
    common::buffer_string_append(b, "\n");
    *file = e;
    return has && !engine->options->diag_nocaret && !d->no_snippet &&
           d->loc - e.location_base < e.lex_file->size;
}

/* -fdiagnostics-parseable-fixits: a line per fix-it after the record's snippet, as clang
   (TextDiagnostic::emitParseableFixits): 1-based byte columns, the end exclusive, the file
   name and the text escaped as LLVM's write_escaped */
static void esc(common::Buffer *b, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        auto ch = static_cast<unsigned char>(s[i]);

        if (ch == '\\' || ch == '"')
            common::buffer_format_append(b, "\\%c", ch);
        else if (ch == '\t')
            common::buffer_string_append(b, "\\t");
        else if (ch == '\n')
            common::buffer_string_append(b, "\\n");
        else if (ch < 0x20 || ch >= 0x7f)
            common::buffer_format_append(b, "\\%03o", ch);
        else
            common::buffer_append(b, s + i, 1);
    }
}

void fixits_parseable_render(diag::Engine *engine, common::Buffer *b,
                             const diag::Record *d)
{
    if (!engine->options->diag_parseable) [[likely]]
        return;
    for (uint32_t i = 0; i < d->nfix; i++) {
        const char *nb = nullptr, *ne = nullptr;
        uint32_t lb = 0, le = 0, l1 = 0, c1 = 0, l2 = 0, c2 = 0;

        if (!diag::location_presumed(engine, d->fix[i].b, &nb, &lb, &l1, &c1) ||
            !diag::location_presumed(engine, d->fix[i].e, &ne, &le, &l2, &c2) ||
            lb != le || memcmp(nb, ne, lb))
            continue;
        common::buffer_string_append(b, "fix-it:\"");
        esc(b, nb, lb);
        common::buffer_format_append(b, "\":{%u:%u-%u:%u}:\"", l1, c1, l2, c2);
        esc(b, d->fix[i].s, strlen(d->fix[i].s));
        common::buffer_string_append(b, "\"\n");
    }
}

/* one record in clang's text format */
void clang_record_render(diag::Engine *engine, common::Buffer *b,
                         const diag::Record *d)
{
    diag::SourceFile e{};
    /* clang (DiagnosticRenderer): no snippet again for a record at the previous one's
	   location without ranges or fix-its, unless it follows a note and is no note */
    bool same = d->loc + 1 == engine->previous_location && !d->nspan &&
                !d->nfix &&
                !(engine->previous_level == diag::LevelNote &&
                  d->level != diag::LevelNote);

    engine->previous_location = d->loc + 1, engine->previous_level = d->level;
    if (diag::head_render(engine, b, d, &e) && !same) {
        snippet_render(engine, b, &e, d);
        diag::fixits_parseable_render(engine, b, d);
    }
}

void clang_render(diag::Engine *engine, common::Buffer *b, diag::Record *d)
{
    diag::clang_record_render(engine, b, d);
}

} // namespace diag

} // extern "C++"
