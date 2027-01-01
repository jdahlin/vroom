/* vcc front end: #pragma pack, weak, visibility, ms_struct and STDC */
module;

#include <algorithm>
#include <array>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/literal.h"
#include "frontend/lex/keywords.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* pack[npack-1] is the current value (bytes, 0: default), the entries below
   are saved ones, packid[i] the label of pack[i] (0: none) */
static void pragma_pack_set(Context *c, uint32_t v)
{
    if (!c->npack)
        c->pack[0] = 0, c->packid[0] = 0, c->npack = 1;
    c->pack[c->npack - 1] = v;
}

/*
 * What a #pragma pack asks.
 *
 * [impl.clang] HandlePragmaPack: "pack(N)", "pack()", "pack(show)",
 * "pack(push[, label][, N])" and "pack(pop[, label][, N])"; N an integer
 * literal, 0 (the default) or a power of two to 16.  One that is anything
 * else, or that is followed by a token, is ignored whole.
 */
struct PragmaPack {
    enum class Action : uint8_t { Ignored, Set, Push, Pop };

    /* more tokens than a valid one has, so that no caller keeps the rest */
    static constexpr size_t most_tokens = 8;

    Action action = Action::Ignored;
    /* Push and Pop; empty: none */
    std::string_view label;
    /* the packing afterwards, 0 the default; Push and Pop may leave it */
    bool sets = false;
    uint8_t value = 0;
};

static bool pragma_pack_is_label(std::string_view token)
{
    if (token.empty())
        return false;
    char first = token[0];
    return (first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') ||
           first == '_' || first == '$' ||
           static_cast<unsigned char>(first) >= 0x80;
}

static unsigned pragma_pack_digit(char c)
{
    if (c >= '0' && c <= '9')
        return static_cast<unsigned>(c - '0');
    if (c >= 'a' && c <= 'f')
        return static_cast<unsigned>(c - 'a') + 10;
    if (c >= 'A' && c <= 'F')
        return static_cast<unsigned>(c - 'A') + 10;
    return 99;
}

/* an integer literal of any base and suffix, with its separators, that is a
   packing */
static bool pragma_pack_value_read(std::string_view token, uint8_t &value)
{
    unsigned base = 10;
    if (token.size() > 1 && token[0] == '0') {
        base = 8;
        if (token.size() > 2 && (token[1] == 'x' || token[1] == 'X'))
            base = 16;
        else if (token.size() > 2 && (token[1] == 'b' || token[1] == 'B'))
            base = 2;
        if (base != 8)
            token.remove_prefix(2);
    }
    unsigned read = 0;
    bool digits = false;
    while (!token.empty() &&
           (token[0] == '\'' || pragma_pack_digit(token[0]) < base)) {
        if (token[0] != '\'') {
            digits = true;
            read = read * base + pragma_pack_digit(token[0]);
        }
        if (read > 16)
            return false;
        token.remove_prefix(1);
    }
    for (char c : token)
        if (c != 'u' && c != 'U' && c != 'l' && c != 'L')
            return false;
    value = static_cast<uint8_t>(read);
    return digits && (read & (read - 1)) == 0;
}

/* the operands, from "(" on, by their spelling */
static PragmaPack pragma_pack_read(const std::string_view *tokens, size_t count)
{
    PragmaPack asked;
    size_t at = 1;
    bool valued = false;
    if (count < 2 || tokens[0] != "(" || tokens[count - 1] != ")")
        return {};
    size_t end = count - 1;
    if (at == end) {
        asked = {.action = PragmaPack::Action::Set, .sets = true};
    } else if (tokens[at] == "push" || tokens[at] == "pop") {
        asked.action = PragmaPack::Action::Push;
        if (tokens[at] == "pop")
            asked.action = PragmaPack::Action::Pop;
        at++;
        if (at + 1 < end && tokens[at] == "," &&
            pragma_pack_is_label(tokens[at + 1])) {
            asked.label = tokens[at + 1];
            at += 2;
        }
        if (at + 1 < end && tokens[at] == ",") {
            valued = true;
            at++;
        }
    } else {
        asked.action = PragmaPack::Action::Set;
        valued = true;
    }
    if (valued) {
        if (!pragma_pack_value_read(tokens[at], asked.value))
            return {};
        asked.sets = true;
        at++;
    }
    if (at != end)
        return {};
    return asked;
}

/* the next token of a pragma's text (separators: ' is one in a number, C23), comments and white space skipped; empty
   at the end */
static std::string_view pragma_token_take(const char **s, const char *e,
                                          bool separators)
{
    const char *p = *s;

    for (;;) {
        std::string_view rest(p, static_cast<size_t>(e - p));
        size_t skipped = 0;
        if (rest.starts_with("//"))
            skipped = rest.size();
        else if (rest.starts_with("/*"))
            skipped = std::min(rest.find("*/", 2), rest.size() - 2) + 2;
        else if (!rest.empty() && strchr(" \t\v\f\r\n", rest[0]))
            skipped = 1;
        else if (rest.starts_with("\\\n"))
            skipped = 2;
        if (!skipped)
            break;
        p += skipped;
    }
    const char *b = p;
    while (p < e && (isalnum(static_cast<unsigned char>(*p)) || *p == '_' ||
                     *p == '$' || *p == '.' || (separators && *p == '\'') ||
                     static_cast<unsigned char>(*p) >= 0x80))
        p++;
    if (p == b && p < e)
        p++;
    *s = p;
    return {b, static_cast<size_t>(p - b)};
}

static void pragma_pack_push(Context *c, uint64_t label)
{
    uint32_t current = 0;

    if (c->npack)
        current = c->pack[c->npack - 1];
    else
        c->pack[0] = 0, c->npack = 1;
    if (c->npack == 64)
        return;
    c->packid[c->npack - 1] = label;
    c->pack[c->npack] = current, c->packid[c->npack] = 0;
    c->npack++;
}

/* [impl.clang] "options align=NAME" and "align=NAME", `s` after align: an
   entry on #pragma pack's stack, which reset takes off */
static void pragma_align_parse(Context *c, const char *s, const char *e,
                               uint32_t loc)
{
    bool assigned = pragma_token_take(&s, e, false) == "=";
    std::string_view name = pragma_token_take(&s, e, false);

    if (!assigned || !pragma_token_take(&s, e, false).empty())
        return;
    if (name == "reset") {
        if (c->npack > 1)
            c->npack--, c->packid[c->npack - 1] = 0;
    } else if (name == "packed") {
        pragma_pack_push(c, 0);
        pragma_pack_set(c, 1);
    } else if (name == "natural" || name == "native" || name == "power") {
        pragma_pack_push(c, 0);
        pragma_pack_set(c, 0);
    } else if (name == "mac68k") {
        report_error(c, loc,
                     "mac68k alignment pragma is not supported on this target");
    }
}

static void pragma_pack_parse(Context *c, const char *s, const char *e)
{
    std::array<std::string_view, PragmaPack::most_tokens> tokens;
    size_t count = 0;

    while (count < tokens.size()) {
        tokens[count] = pragma_token_take(&s, e, c->o->std == 23);
        if (tokens[count].empty())
            break;
        count++;
    }
    PragmaPack asked = pragma_pack_read(tokens.data(), count);
    uint64_t label = 0;
    if (!asked.label.empty())
        label = common::hash_fnv1a(asked.label.data(), asked.label.size()) | 1;
    if (asked.action == PragmaPack::Action::Push) {
        pragma_pack_push(c, label);
    } else if (asked.action == PragmaPack::Action::Pop && c->npack > 1) {
        if (!label)
            c->npack--;
        else
            for (int i = c->npack - 2; i >= 0; i--)
                if (c->packid[i] == label) {
                    c->npack = i + 1;
                    break;
                }
        c->packid[c->npack - 1] = 0;
    }
    if (asked.sets)
        pragma_pack_set(c, asked.value);
}

/* the code after this pragma reads the floating-point environment, its rounding mode or its
   exceptions: Microsoft's fenv_access(on) and float_control(except, on), clang fp
   exceptions(strict) or (maytrap); STDC FENV_ACCESS is pragma_stdc_parse's */
static bool pragma_reads_environment(const char *s, const char *e)
{
    std::array<char, 128> kept = {};
    size_t length = 0;

    for (; s < e && length < kept.size(); s++)
        if (*s != ' ' && *s != '\t')
            kept[length++] = *s;
    const std::string_view text(kept.data(), length);
    if (text.starts_with("clangfp"))
        return text.contains("exceptions(strict)") ||
               text.contains("exceptions(maytrap)");
    return text.starts_with("fenv_access(on") ||
           text.starts_with("float_control(except,on");
}

/* the word at *s, spaces and tabs skipped before and after it */
static std::string_view pragma_word_take(const char **s, const char *e)
{
    const char *p = *s;

    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    const char *b = p;
    while (p < e && *p != ' ' && *p != '\t')
        p++;
    std::string_view word(b, static_cast<size_t>(p - b));
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    *s = p;
    return word;
}

/* #pragma STDC FP_CONTRACT and FENV_ACCESS (C11 6.10.6p2): in force to the end of the compound
   statement, or of the file; compound_statement_parse puts the outer state back */
static void pragma_stdc_parse(Context *c, const char *s, const char *e)
{
    std::string_view name = pragma_word_take(&s, e),
                     value = pragma_word_take(&s, e);
    unsigned state = c->fp_state;

    if (value != "ON" && value != "OFF" && value != "DEFAULT")
        return;
    if (name == "FP_CONTRACT") {
        state &= ~static_cast<unsigned>(AstBodyFlagNoContraction |
                                        AstBodyFlagContraction);
        if (value == "OFF")
            state |= AstBodyFlagNoContraction;
        else if (value == "ON")
            state |= AstBodyFlagContraction;
    } else if (name == "FENV_ACCESS") {
        state &= ~static_cast<unsigned>(AstBodyFlagFenvAccess);
        if (value == "ON")
            state |= AstBodyFlagFenvAccess;
    } else {
        return;
    }
    c->fp_state = static_cast<uint8_t>(state);
    c->fp_state_seen |= c->fp_state;
}

/* the string literals of a pragma's text, one behind the other, joined to one string of the unit:
   its index + 1, as an attribute's */
static uint32_t pragma_strings_join(Context *c, std::string_view text)
{
    auto *keep = static_cast<char *>(heap_allocate(c, text.size() + 1));
    size_t size = 0;

    while (text.starts_with('"')) {
        text.remove_prefix(1);
        size_t end = text.find('"');
        if (end == std::string_view::npos)
            break;
        memcpy(keep + size, text.data(), end);
        size += end;
        text.remove_prefix(end + 1);
        while (text.starts_with(' ') || text.starts_with('\t'))
            text.remove_prefix(1);
    }
    keep[size] = 0;
    c->strs[c->nstr] = VCC_LITERAL(Cstr, keep, static_cast<uint32_t>(size + 1),
                                   1, lex::LexTokenString);
    return ++c->nstr;
}

/* what an attribute push has from the first string of its target("...") on; empty: it pushes
   another attribute */
static std::string_view pragma_target_strings(std::string_view pushed)
{
    constexpr std::string_view name = "target";
    size_t at = pushed.find(name);

    if (at == std::string_view::npos)
        return {};
    pushed.remove_prefix(at + name.size());
    size_t quote = pushed.find('"');
    if (quote == std::string_view::npos ||
        pushed.find_first_not_of("_ \t(") != quote)
        return {};
    pushed.remove_prefix(quote);
    return pushed;
}

/* #pragma clang attribute [NAME.]push(attribute, apply_to = ...) and [NAME.]pop (clang's Language
   Extensions): of the attributes only target has an effect here */
static void pragma_attribute_parse(Context *c, std::string_view text,
                                   uint32_t loc)
{
    std::string_view verb = text;

    if (size_t open = text.find('('); open != std::string_view::npos) {
        verb.remove_suffix(text.size() - open);
        text.remove_prefix(open);
    }
    while (verb.ends_with(' ') || verb.ends_with('\t'))
        verb.remove_suffix(1);
    if (verb.ends_with("pop")) {
        if (c->target_region == c->attribute_regions)
            c->target_region = 0;
        if (c->attribute_regions)
            c->attribute_regions--;
        return;
    }
    if (!verb.ends_with("push"))
        return;
    c->attribute_regions++;
    if (c->target_region)
        return;
    std::string_view features = pragma_target_strings(text);
    if (features.empty())
        return;
    Attrs parsed = {};
    x86_target_attribute_parse(c, &parsed, pragma_strings_join(c, features),
                               loc);
    if (!parsed.x86_target)
        return;
    c->target_region = c->attribute_regions;
    c->target_region_features = parsed.x86_features;
}

/* #pragma: STDC, pack, weak and clang attribute change semantics; the rest is ignored here */
void pragma_parse(Context *c, const pp::Ptok *t)
{
    const char *s = t->s, *e = t->s + t->len;

    if (static_cast<size_t>(e - s) < 11 || memcmp(s, "pragma", 6))
        return;
    s += 6;
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    if (e - s > 5 && !memcmp(s, "STDC", 4) && (s[4] == ' ' || s[4] == '\t')) {
        pragma_stdc_parse(c, s + 4, e);
        return;
    }
    if (e - s >= 4 && !memcmp(s, "weak", 4) &&
        (e - s == 4 || s[4] == ' ' || s[4] == '\t')) {
        pragma_weak_parse(c, s + 4, e, t->s, t->loc, false);
        return;
    }
    constexpr std::string_view rename = "redefine_extname";
    std::string_view text(s, static_cast<size_t>(e - s));
    if (text.starts_with(rename) &&
        (text.size() == rename.size() || text[rename.size()] == ' ' ||
         text[rename.size()] == '\t')) {
        pragma_weak_parse(c, s + rename.size(), e, t->s, t->loc, true);
        return;
    }
    constexpr std::string_view attribute = "clang attribute";
    if (text.starts_with(attribute)) {
        text.remove_prefix(attribute.size());
        pragma_attribute_parse(c, text, t->loc);
        return;
    }
    if (e - s > 14 && !memcmp(s, "GCC visibility", 14)) {
        /* #pragma GCC visibility push(hidden) / pop: the default for later declarations */
        const char *q = s + 14;

        while (q < e && (*q == ' ' || *q == '\t'))
            q++;
        if (e - q >= 3 && !memcmp(q, "pop", 3)) {
            if (c->nvis)
                c->nvis--;
        } else if (e - q >= 4 && !memcmp(q, "push", 4)) {
            const auto *a = static_cast<const char *>(
                memchr(q, '(', static_cast<size_t>(e - q)));
            const char *b{};
            if (a)
                b = static_cast<const char *>(
                    memchr(a, ')', static_cast<size_t>(e - a)));

            if (a && b && c->nvis < 16) {

                for (a++; a < b && (*a == ' ' || *a == '\t'); a++)
                    ;
                while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
                    b--;
                auto n = static_cast<size_t>(b - a);
                auto *keep = static_cast<char *>(heap_allocate(c, n + 1));
                memcpy(keep, a, n);
                keep[n] = 0;
                c->strs[c->nstr] = VCC_LITERAL(Cstr, keep, (uint32_t)(n + 1), 1,
                                               lex::LexTokenString);
                c->visstk[c->nvis++] =
                    ++c->nstr; /* (string index + 1, as attrs.visibility) */
            }
        }
        return;
    }
    /* (off is the default, and does not take back what a function before it was) */
    if (pragma_reads_environment(s, e))
        c->floating_environment = true;
    if (e - s >= 9 && !memcmp(s, "ms_struct", 9) &&
        (e - s == 9 || s[9] == ' ' || s[9] == '\t')) {
        s += 9;
        while (s < e && (*s == ' ' || *s == '\t'))
            s++;
        c->ms_struct = e - s >= 2 && !memcmp(s, "on", 2);
        return;
    }
    const char *after = s;
    std::string_view word = pragma_token_take(&after, e, false);
    if (word == "options")
        word = pragma_token_take(&after, e, false);
    if (word == "align") {
        pragma_align_parse(c, after, e, t->loc);
        return;
    }
    if (static_cast<size_t>(e - s) < 4 || memcmp(s, "pack", 4))
        return;
    pragma_pack_parse(c, s + 4, e);
}

} // namespace cc

} // extern "C++"
