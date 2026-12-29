/* The linker script's character scanner: skipping, tokens, names and patterns. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- script parser ---------------- */

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
extern constexpr common::IndexedTable<uint8_t, 256> script_character_classes =
    common::indexed_table<uint8_t, 256>(
        {{0, ld::LdCharacterNameEnd | ld::LdCharacterPatternEnd |
                 ld::LdCharacterIdentifier},
         {' ', ld::LdCharacterNameEnd | ld::LdCharacterPatternEnd},
         {'\t', ld::LdCharacterNameEnd | ld::LdCharacterPatternEnd},
         {'\r', ld::LdCharacterNameEnd | ld::LdCharacterPatternEnd},
         {'\n', ld::LdCharacterNameEnd | ld::LdCharacterPatternEnd},
         {'(', ld::LdCharacterNameEnd | ld::LdCharacterPatternEnd},
         {')', ld::LdCharacterNameEnd | ld::LdCharacterPatternEnd},
         {'{', ld::LdCharacterNameEnd},
         {'}', ld::LdCharacterNameEnd},
         {':', ld::LdCharacterNameEnd},
         {';', ld::LdCharacterNameEnd},
         {',', ld::LdCharacterNameEnd},
         {'=', ld::LdCharacterNameEnd},
         {'0', '9', LD_CHARACTER_ALPHANUMERIC},
         {'A', 'Z', LD_CHARACTER_ALPHANUMERIC},
         {'a', 'z', LD_CHARACTER_ALPHANUMERIC},
         {'_', LD_CHARACTER_ALPHANUMERIC},
         {'.', LD_CHARACTER_ALPHANUMERIC},
         {'$', ld::LdCharacterIdentifier}});

void script_whitespace_skip(ld::Context *ctx)
{
    for (;;) {
        while (ctx->script.cursor < ctx->script.end &&
               (*ctx->script.cursor == ' ' || *ctx->script.cursor == '\t' ||
                *ctx->script.cursor == '\n' || *ctx->script.cursor == '\r'))
            ctx->script.cursor++;
        if (ctx->script.cursor + 1 < ctx->script.end &&
            ctx->script.cursor[0] == '/' && ctx->script.cursor[1] == '*') {
            const char *e = strstr(ctx->script.cursor + 2, "*/");
            if (e) {
                ctx->script.cursor = e + 2;
            } else {
                ctx->script.cursor = ctx->script.end;
            }
            continue;
        }
        /* a '#' comment runs to the end of its line, as ld.lld reads it */
        if (ctx->script.cursor < ctx->script.end &&
            *ctx->script.cursor == '#') {
            while (ctx->script.cursor < ctx->script.end &&
                   *ctx->script.cursor != '\n')
                ctx->script.cursor++;
            continue;
        }
        break;
    }
}
bool script_is_at_end(ld::Context *ctx)
{
    ld::script_whitespace_skip(ctx);
    return ctx->script.cursor >= ctx->script.end;
}
bool script_character_peek(ld::Context *ctx, char c)
{
    ld::script_whitespace_skip(ctx);
    return ctx->script.cursor < ctx->script.end && *ctx->script.cursor == c;
}
bool script_character_consume(ld::Context *ctx, char c)
{
    if (ld::script_character_peek(ctx, c)) {
        ctx->script.cursor++;
        return true;
    }
    return false;
}
void script_error_report(ld::Context *ctx, const char *what)
{
    int line = 1;
    for (const char *p = ctx->script.file; p < ctx->script.cursor; p++)
        line += *p == '\n';
    ld::error_report(ctx, "linker script line %d: %s near '%.20s'", line, what,
                     ctx->script.cursor);
}
void script_character_expect(ld::Context *ctx, char c)
{
    if (!ld::script_character_consume(ctx, c)) {
        std::array<char, 32> m;
        snprintf(m.data(), sizeof m, "expected '%c'", c);
        ld::script_error_report(ctx, m.data());
        ctx->script.cursor = ctx->script.end;
    }
}
char *script_text_duplicate(const char *b, const char *e)
{
    char *p =
        static_cast<char *>(ld::region_alloc(static_cast<size_t>(e - b + 1)));
    memcpy(p, b, static_cast<size_t>(e - b));
    p[e - b] = 0;
    return p;
}
/* statement-level name: up to whitespace or one of (){}:;,= */
char *script_name_parse(ld::Context *ctx)
{
    ld::script_whitespace_skip(ctx);
    const char *b = ctx->script.cursor;
    if (ctx->script.cursor < ctx->script.end && *ctx->script.cursor == '"') {
        const char *e = static_cast<const char *>(memchr(
            ctx->script.cursor + 1, '"',
            static_cast<size_t>(ctx->script.end - ctx->script.cursor - 1)));
        if (!e) {
            ld::script_error_report(ctx, "unterminated string");
            ctx->script.cursor = ctx->script.end;
            return ld::region_string_duplicate("");
        }
        ctx->script.cursor = e + 1;
        return ld::script_text_duplicate(b + 1, e);
    }
    while (ctx->script.cursor < ctx->script.end &&
           !(ld::script_character_classes[static_cast<unsigned char>(
                 *ctx->script.cursor)] &
             ld::LdCharacterNameEnd))
        ctx->script.cursor++;
    return ld::script_text_duplicate(b, ctx->script.cursor);
}
/* name inside a pattern list or ADDR(): up to whitespace or parens */
char *script_pattern_name_parse(ld::Context *ctx)
{
    ld::script_whitespace_skip(ctx);
    const char *b = ctx->script.cursor;
    while (ctx->script.cursor < ctx->script.end &&
           !(ld::script_character_classes[static_cast<unsigned char>(
                 *ctx->script.cursor)] &
             ld::LdCharacterPatternEnd))
        ctx->script.cursor++;
    return ld::script_text_duplicate(b, ctx->script.cursor);
}

} // namespace ld

} // extern "C++"
