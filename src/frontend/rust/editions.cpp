/*
 * editions.cpp: the lints about what a later edition reads in another way:
 * names that are its keywords, and paths from a crate's root.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

class KeywordNames
{
  public:
    explicit KeywordNames(Unit &of) : unit(of)
    {
    }
    void run();

  private:
    void name(const Token &t, const char *before, uint32_t edition);

    Unit &unit;
};

void KeywordNames::name(const Token &t, const char *before, uint32_t edition)
{
    Lint lint = Lint::KeywordIdents2018;
    if (edition > 2018)
        lint = Lint::KeywordIdents2024;
    unit.lint(lint, t.at, "`%s%.*s` is a keyword in the %u edition", before,
              unit.length_of(t.name), unit.text_of(t.name), edition);
}

/* (rustc looks at each file for itself, by the levels that it says) */
void KeywordNames::run()
{
    const uint32_t edition = unit.root->edition;
    const List<Token> tokens =
        tokens_of(unit, unit.main_source, {.edition = edition});
    uint32_t depth = 0, macro_depth = 0; /* the outermost macro's brackets */
    uint32_t matcher_depth = 0, body = UINT32_MAX;
    for (uint32_t i = 0; i < tokens.count; i++) {
        const Token &t = tokens[i];
        if (opens(t.kind)) {
            depth++;
            /* `macro a(...) { ... }` */
            const bool is_definition =
                i > 1 && tokens[i - 2].kind == TokenKind::Identifier &&
                unit.is_named(tokens[i - 2].name, "macro") &&
                tokens[i - 1].kind == TokenKind::Identifier;
            const bool is_call =
                (i && tokens[i - 1].kind == TokenKind::Not) ||
                (i > 1 && tokens[i - 2].kind == TokenKind::Not &&
                 tokens[i - 1].kind == TokenKind::Identifier);
            if (!macro_depth && (is_definition || is_call || i == body))
                macro_depth = depth;
            if (is_definition && t.kind == TokenKind::LeftParenthesis)
                matcher_depth = depth;
        } else if (closes(t.kind)) {
            if (macro_depth == depth)
                macro_depth = 0;
            if (matcher_depth == depth) {
                matcher_depth = 0;
                body = i + 1;
            }
            depth--;
        }
        if (t.is_raw || (i && tokens[i - 1].kind == TokenKind::Dollar))
            continue;
        if (t.kind == TokenKind::Lifetime && unit.is_named(t.name, "gen"))
            name(t, "'", 2024);
        if (t.kind != TokenKind::Identifier)
            continue;
        if (edition < 2018 &&
            (unit.is_named(t.name, "async") || unit.is_named(t.name, "await") ||
             unit.is_named(t.name, "try") ||
             (unit.is_named(t.name, "dyn") && !macro_depth)))
            name(t, "", 2018);
        else if (unit.is_named(t.name, "gen"))
            name(t, "", 2024);
    }
}

} // namespace

void check_keyword_names(Unit &unit)
{
    if (unit.has_levels && unit.root->edition < 2024 &&
        (unit.may_deny(Lint::KeywordIdents2018) ||
         unit.may_deny(Lint::KeywordIdents2024)))
        KeywordNames(unit).run();
}

/* `::m::A` and `use m::A`, before the edition 2018: m is of the crate's root */
void Unit::check_rooted(const Path &p)
{
    if (quiet || !has_levels || p.scope->in_core || p.is_crate ||
        edition_at(p.at, *p.scope) >= 2018)
        return;
    if (!p.segments.empty()) {
        const Name first = p.segments[0].name;
        if (is_named(first, "crate") || is_named(first, "self") ||
            is_named(first, "super") || is_named(first, "$crate"))
            return;
        /* (`extern crate m;`: the same in either) */
        const Definitions *d = definitions(p.scope->root(), first);
        if (!d && crate_named(p.scope, first))
            return;
        if (d && d->type.by && d->type.by->path && d->type.by->path->is_crate &&
            d->type.by->path->segments[0].name == first)
            return;
    }
    lint(Lint::AbsolutePaths, p.at,
         "absolute paths must start with `self`, `super`, `crate`, or an "
         "external crate name in the 2018 edition");
}

} // namespace rust

} // extern "C++"
