/* Syntax highlighting of the source lines a diagnostic quotes, in clang's
   colours: keywords blue, literals green, comments yellow.  The tokens are the
   file's (lex::File::tok); a comment is what lies between two of them. */
module;

#include <algorithm>
#include <array>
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

enum class SourceColor : uint8_t { Plain, Keyword, Literal, Comment };

/* what a word is a keyword in: every language, C++ only, C++ and C23 */
enum class KeywordIn : uint8_t { All, Cxx, CxxAndC23 };

struct HighlightWord {
    const char *name;
    KeywordIn in;
    SourceColor color;
};

static constexpr HighlightWord word(const char *n, KeywordIn in, SourceColor c)
{
    return {.name = n, .in = in, .color = c};
}
static constexpr HighlightWord kw(const char *n)
{
    return word(n, KeywordIn::All, SourceColor::Keyword);
}
static constexpr HighlightWord cxx(const char *n)
{
    return word(n, KeywordIn::Cxx, SourceColor::Keyword);
}
static constexpr HighlightWord c23(const char *n)
{
    return word(n, KeywordIn::CxxAndC23, SourceColor::Keyword);
}

/* true, false, nullptr and __func__ are literals to clang */
static constexpr auto highlight_words = std::to_array<HighlightWord>({
    kw("_Alignas"),
    kw("_Alignof"),
    kw("_Atomic"),
    kw("_BitInt"),
    kw("_Bool"),
    kw("_Complex"),
    kw("_Generic"),
    kw("_Noreturn"),
    kw("_Static_assert"),
    kw("_Thread_local"),
    word("__FUNCTION__", KeywordIn::All, SourceColor::Literal),
    word("__PRETTY_FUNCTION__", KeywordIn::All, SourceColor::Literal),
    kw("__alignof"),
    kw("__alignof__"),
    kw("__asm"),
    kw("__asm__"),
    kw("__attribute"),
    kw("__attribute__"),
    kw("__auto_type"),
    kw("__const"),
    kw("__const__"),
    kw("__extension__"),
    word("__func__", KeywordIn::All, SourceColor::Literal),
    kw("__inline"),
    kw("__inline__"),
    kw("__int128"),
    kw("__label__"),
    kw("__restrict"),
    kw("__restrict__"),
    kw("__signed"),
    kw("__signed__"),
    kw("__thread"),
    kw("__typeof"),
    kw("__typeof__"),
    kw("__volatile"),
    kw("__volatile__"),
    c23("alignas"),
    c23("alignof"),
    kw("asm"),
    kw("auto"),
    c23("bool"),
    kw("break"),
    kw("case"),
    cxx("catch"),
    kw("char"),
    cxx("char16_t"),
    cxx("char32_t"),
    cxx("char8_t"),
    cxx("class"),
    cxx("co_await"),
    cxx("co_return"),
    cxx("co_yield"),
    cxx("concept"),
    kw("const"),
    cxx("const_cast"),
    cxx("consteval"),
    c23("constexpr"),
    cxx("constinit"),
    kw("continue"),
    cxx("decltype"),
    kw("default"),
    cxx("delete"),
    kw("do"),
    kw("double"),
    cxx("dynamic_cast"),
    kw("else"),
    kw("enum"),
    cxx("explicit"),
    cxx("export"),
    kw("extern"),
    word("false", KeywordIn::CxxAndC23, SourceColor::Literal),
    kw("float"),
    kw("for"),
    cxx("friend"),
    kw("goto"),
    kw("if"),
    kw("inline"),
    kw("int"),
    kw("long"),
    cxx("mutable"),
    cxx("namespace"),
    cxx("new"),
    cxx("noexcept"),
    word("nullptr", KeywordIn::CxxAndC23, SourceColor::Literal),
    cxx("operator"),
    cxx("private"),
    cxx("protected"),
    cxx("public"),
    kw("register"),
    cxx("reinterpret_cast"),
    cxx("requires"),
    kw("restrict"),
    kw("return"),
    kw("short"),
    kw("signed"),
    kw("sizeof"),
    kw("static"),
    c23("static_assert"),
    cxx("static_cast"),
    kw("struct"),
    kw("switch"),
    cxx("template"),
    cxx("this"),
    c23("thread_local"),
    cxx("throw"),
    word("true", KeywordIn::CxxAndC23, SourceColor::Literal),
    cxx("try"),
    kw("typedef"),
    cxx("typeid"),
    cxx("typename"),
    kw("typeof"),
    c23("typeof_unqual"),
    kw("union"),
    kw("unsigned"),
    cxx("using"),
    cxx("virtual"),
    kw("void"),
    kw("volatile"),
    cxx("wchar_t"),
    kw("while"),
});

static SourceColor word_color(const diag::Engine *engine, const char *s,
                              uint32_t n)
{
    for (const HighlightWord &w : highlight_words) {
        if (strncmp(w.name, s, n) || w.name[n])
            continue;
        if (w.in == KeywordIn::Cxx && !engine->options->cxx)
            break;
        if (w.in == KeywordIn::CxxAndC23 && !engine->options->cxx &&
            !engine->options->c23)
            break;
        return w.color;
    }
    return SourceColor::Plain;
}

static SourceColor token_color(const diag::Engine *engine, const char *s,
                               const lex::Token *t)
{
    if (t->kind == lex::LexTokenIdentifier)
        return word_color(engine, s + t->off, t->len);
    if (t->kind >= lex::LexTokenNumber && t->kind <= lex::LexTokenUtf32String)
        return SourceColor::Literal;
    return SourceColor::Plain;
}

/* the comment in [b, e), a stretch with no token: all but its blank ends */
static void comment_mark(const char *s, uint32_t b, uint32_t e, uint32_t ls,
                         uint32_t le, uint8_t *color)
{
    b = std::max(b, ls);
    e = std::min(e, le);
    while (b < e && strchr(" \t\r\n\v\f\\", s[b]))
        b++;
    while (e > b && strchr(" \t\r\n\v\f\\", s[e - 1]))
        e--;
    if (b < e)
        memset(color + (b - ls), static_cast<int>(SourceColor::Comment), e - b);
}

uint8_t *source_line_colors(const diag::Engine *engine,
                            const diag::SourceFile *e, uint32_t ls, uint32_t le)
{
    const lex::File *f = e->lex_file;

    if (!engine->color || !f->tok || le <= ls)
        return nullptr;
    /* (a process that ends after its job gave them back) */
    lex::file_tokens_restore(f);
    const lex::Token *end = f->tok + f->ntok;
    auto *color = static_cast<uint8_t *>(calloc(le - ls, 1));
    /* the first token that ends after ls */
    const lex::Token *t = std::partition_point(
        f->tok, end, [ls](const lex::Token &x) { return x.off + x.len <= ls; });
    uint32_t gap = 0;

    if (t != f->tok)
        gap = t[-1].off + t[-1].len;
    for (; t != end && t->off < le; t++) {
        uint32_t tb = std::max(t->off, ls), te = std::min(t->off + t->len, le);

        comment_mark(f->src, gap, t->off, ls, le, color);
        if (tb < te)
            memset(color + (tb - ls),
                   static_cast<int>(token_color(engine, f->src, t)), te - tb);
        gap = t->off + t->len;
    }
    uint32_t next = f->size;

    if (t != end)
        next = t->off;
    comment_mark(f->src, gap, next, ls, le, color);
    return color;
}

void source_color_switch(common::Buffer *b, const uint8_t *color, uint32_t i,
                         uint32_t n)
{
    static constexpr auto escape = std::to_array<const char *>(
        {"\033[0m", "\033[0;34m", "\033[0;32m", "\033[0;33m"});
    uint8_t before = 0, now = 0; /* SourceColor::Plain */

    if (!color)
        return;
    if (i > 0)
        before = color[i - 1];
    if (i < n)
        now = color[i];
    if (before != now)
        common::buffer_string_append(b, escape[now]);
}

} // namespace diag

} // extern "C++"
