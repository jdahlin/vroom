/* The parser's source-text queries: limits, include point, token text and extent, `defined`. */
#include <array>
#include "pp-internal.h"
#include "common/buffer.h"
#include <ctype.h>
#include <errno.h>

namespace pp
{

int option_error_limit(const pp::Context *p)
{
    return p->options->error_limit;
}
int option_spell_limit(const pp::Context *p)
{
    return p->options->spell_limit;
}

uint32_t main_file_end(const pp::Context *p)
{
    const pp::FileEntry *e = &p->files[0];
    uint32_t n = e->lex_file->size;

    return e->location_base +
           (n && e->lex_file->src[n - 1] == '\n' ? n - 1 : n);
}

/* where an #include for a diagnostic at loc goes: the start of the line after the last
   #include before loc in loc's file, else the file's first line; UINT32_MAX: not in a file */
uint32_t include_point_find(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e;
    const char *s;
    uint32_t end, at = 0, i = 0;

    if (!pp::location_is_valid(p, loc, &e))
        return UINT32_MAX;
    s = e->lex_file->src;
    end = loc - e->location_base;
    while (i < end) {
        uint32_t j = i;

        while (j < end && (s[j] == ' ' || s[j] == '\t'))
            j++;
        if (j < end && s[j] == '#') {
            j++;
            while (j < end && (s[j] == ' ' || s[j] == '\t'))
                j++;
            if (end - j > 7 && !memcmp(s + j, "include", 7)) {
                const char *nl =
                    static_cast<const char *>(memchr(s + j, '\n', end - j));

                if (!nl)
                    break;
                at = static_cast<uint32_t>(nl - s) + 1;
            }
        }
        {
            const char *nl =
                static_cast<const char *>(memchr(s + i, '\n', end - i));

            if (!nl)
                break;
            i = static_cast<uint32_t>(nl - s) + 1;
        }
    }
    return e->location_base + at;
}

const char *source_text(const pp::Context *p, uint32_t b, uint32_t e,
                        size_t *len)
{
    const pp::FileEntry *f;

    if (e < b || !pp::location_is_valid(p, b, &f) ||
        e - f->location_base > f->lex_file->size)
        return nullptr;
    *len = e - b;
    return f->lex_file->src + (b - f->location_base);
}

/* -Winvalid-pp-token: an unknown token that is an unterminated character constant or string */
void token_invalid_report(pp::Context *p, const char *s, uint32_t len,
                          uint32_t loc)
{
    uint32_t i = 0;

    if (i < len && (s[i] == 'L' || s[i] == 'U' || s[i] == 'u'))
        i++;
    if (i < len && s[0] == 'u' && s[i] == '8')
        i++;
    if (i >= len || (s[i] != '\'' && s[i] != '"'))
        return;
    {
        pp::DiagInfo d = {.what = "warning",
                          .loc = loc + i,
                          .r = nullptr,
                          .nr = 0,
                          .fx = nullptr,
                          .nfx = 0,
                          .ms = nullptr,
                          .mlen = 0};

        const char *selected;
        if (s[i] == '"') {
            selected = "'\"'";
        } else {
            selected = "'";
        }
        pp::diag_warning_report(p, "invalid-pp-token", true, nullptr, &d,
                                "missing terminating %s character", selected);
    }
}

/* the source at loc spells s[0, n) as a whole token (not a macro's expansion of it) */
int location_spells(const pp::Context *p, uint32_t loc, const char *s,
                    uint32_t n)
{
    const pp::FileEntry *e;

    if (!pp::location_is_valid(p, loc, &e) ||
        loc - e->location_base + n > e->lex_file->size ||
        memcmp(e->lex_file->src + (loc - e->location_base), s, n))
        return 0;
    return pp::token_end_find(p, loc) == loc + n;
}

/* the source character at loc, -1 if none */
int location_char(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e;

    if (!pp::location_is_valid(p, loc, &e) ||
        loc - e->location_base >= e->lex_file->size)
        return -1;
    return static_cast<unsigned char>(e->lex_file->src[loc - e->location_base]);
}

const char *source_rest(const pp::Context *p, uint32_t b, size_t *len)
{
    const pp::FileEntry *f;

    if (!pp::location_is_valid(p, b, &f))
        return nullptr;
    *len = f->lex_file->size - (b - f->location_base);
    return f->lex_file->src + (b - f->location_base);
}

uint32_t token_end_find(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e;
    const char *s, *end;
    uint32_t off;

    if (!pp::location_is_valid(p, loc, &e))
        return loc + 1;
    s = e->lex_file->src, off = loc - e->location_base,
    end = s + e->lex_file->size;
    if (s + off >= end)
        return loc + 1;
    {
        const char *q = s + off;
        auto ch = static_cast<unsigned char>(*q);

        if (ch == '_' || ch == '$' || ch >= 0x80 ||
            static_cast<unsigned>((ch | 0x20) - 'a') < 26u ||
            static_cast<unsigned>(ch - '0') < 10u) {
            /* identifier or pp-number (1e+5, 0x1p-3) */
            bool num = static_cast<unsigned>(ch - '0') < 10u;

            for (q++; q < end; q++) {
                auto d = static_cast<unsigned char>(*q);

                if (d == '_' || d == '$' || d >= 0x80 ||
                    static_cast<unsigned>((d | 0x20) - 'a') < 26u ||
                    static_cast<unsigned>(d - '0') < 10u || (num && d == '.'))
                    continue;
                if (num && (d == '+' || d == '-') && strchr("eEpP", q[-1]))
                    continue;
                break;
            }
            return loc + static_cast<uint32_t>(q - (s + off));
        }
        if (ch == '"' || ch == '\'') {
            for (q++; q < end && *q != static_cast<char>(ch) && *q != '\n'; q++)
                if (*q == '\\')
                    q++;
            return loc + static_cast<uint32_t>(q + 1 - (s + off));
        }
        {
            static const auto ops = std::to_array<const char *const>(
                {"<<=", ">>=", "...", "->", "++", "--", "<<", ">>",
                 "<=",  ">=",  "==",  "!=", "&&", "||", "*=", "/=",
                 "%=",  "+=",  "-=",  "&=", "^=", "|=", "##"});

            for (const auto *op : ops) {
                size_t l = strlen(op);

                if (static_cast<size_t>(end - q) >= l && !memcmp(q, op, l))
                    return loc + static_cast<uint32_t>(l);
            }
        }
    }
    return loc + 1;
}

int macro_id_is_defined(pp::Context *p, uint32_t id)
{
    return pp::macro_is_defined(p, id);
}

} // namespace pp
