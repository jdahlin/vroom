/* The parser's source-text queries: limits, include point, token text and extent, `defined`. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module pp;

import :internal;

extern "C++" {

namespace pp
{

bool open_failed(const pp::Context *p)
{
    return p->open_failed;
}

int option_spell_limit(const pp::Context *p)
{
    return p->options->spell_limit;
}

uint32_t main_file_end(const pp::Context *p)
{
    const pp::FileEntry *e = &p->files[p->main_file_index];
    uint32_t n = e->lex_file->size;

    return e->location_base +
           (n && e->lex_file->src[n - 1] == '\n' ? n - 1 : n);
}

/* where an #include for a diagnostic at loc goes: the start of the line after the last
   #include before loc in loc's file, else the file's first line; UINT32_MAX: not in a file */
uint32_t include_point_find(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = nullptr;
    const char *s = nullptr;
    uint32_t end = 0, at = 0, i = 0;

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
    const pp::FileEntry *f = nullptr;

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
        diag::Info d = {.what = "warning", .loc = loc + i};

        const char *selected = nullptr;
        if (s[i] == '"') {
            selected = "'\"'";
        } else {
            selected = "'";
        }
        diag::warning_report(&p->diagnostics,
                             diag::warning_of("invalid-pp-token"), &d,
                             "missing terminating %s character", selected);
    }
}

/* the source at loc spells s[0, n) as a whole token (not a macro's expansion of it) */
int location_spells(const pp::Context *p, uint32_t loc, const char *s,
                    uint32_t n)
{
    const pp::FileEntry *e = nullptr;

    if (!pp::location_is_valid(p, loc, &e) ||
        loc - e->location_base + n > e->lex_file->size ||
        memcmp(e->lex_file->src + (loc - e->location_base), s, n))
        return 0;
    return pp::token_end_find(p, loc) == loc + n;
}

/* the source character at loc, -1 if none */
int location_char(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = nullptr;

    if (!pp::location_is_valid(p, loc, &e) ||
        loc - e->location_base >= e->lex_file->size)
        return -1;
    return static_cast<unsigned char>(e->lex_file->src[loc - e->location_base]);
}

uint32_t token_end_find(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = nullptr;
    const char *s = nullptr, *end = nullptr;
    uint32_t off = 0;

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
            if (p->options->split_dollars) [[unlikely]] {
                /* ('$' is a token of its own) */
                const char *b = s + off + 1;
                const void *dollar = memchr(b, '$', static_cast<size_t>(q - b));
                if (ch == '$')
                    q = b;
                else if (dollar)
                    q = static_cast<const char *>(dollar);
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

} // extern "C++"
