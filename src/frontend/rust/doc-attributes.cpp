/*
 * doc-attributes.cpp: what #[doc(...)] may say, and on what.
 */
module;

#include <array>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* what is known, beside alias, keyword, inline, no_inline and test */
static constexpr std::string_view doc_words =
    "attribute auto_cfg cfg fake_variadic hidden html_favicon_url "
    "html_logo_url html_no_source html_playground_url html_root_url "
    "issue_tracker_base_url masked notable_trait rust_logo search_unbox";

/* #[doc(alias = "text")]: false if it is none */
bool Parser::check_doc_alias(const Token &text)
{
    if (text.kind != TokenKind::String) {
        refuse(text.at, "E0539", "malformed `doc` attribute input");
        return false;
    }
    const std::string_view alias = Unit::string_of(text);
    struct Escape {
        char letter;
        const char *spelling;
    };
    for (const Escape &e :
         std::to_array<Escape>({{.letter = '"', .spelling = "'\"'"},
                                {.letter = '\'', .spelling = "'\\''"},
                                {.letter = '\n', .spelling = "'\\n'"},
                                {.letter = '\r', .spelling = "'\\r'"},
                                {.letter = '\t', .spelling = "'\\t'"}}))
        if (alias.contains(e.letter)) {
            refuse(text.at, nullptr,
                   unit.joined("", e.spelling,
                               " character isn't allowed in `#[doc(alias = "
                               "\"...\")]`"));
            return false;
        }
    if (alias.empty())
        refuse(text.at, nullptr,
               "`#[doc(alias = \"...\")]` attribute cannot have empty value");
    else if (alias.starts_with(' ') || alias.ends_with(' '))
        refuse(text.at, nullptr,
               "`#[doc(alias = \"...\")]` cannot start or end with ' '");
    else
        return true;
    return false;
}

/* #[doc(test(...))], from its name on */
void Parser::check_doc_test(uint32_t n)
{
    if (tokens[n + 1].kind != TokenKind::LeftParenthesis) {
        unit.lint(Lint::DocAttributes, tokens[n].at,
                  "`#[doc(test(...)]` takes a list of attributes");
        return;
    }
    const uint32_t end = closing(n + 1);
    for (n += 2; n < end; n++) {
        const std::string_view word = unit.text_at(tokens[n]);
        const Location at = tokens[n].at;
        if (tokens[n].kind != TokenKind::Identifier) {
            refuse(at, nullptr, "malformed `doc` attribute input");
            return;
        }
        if (word != "attr" && word != "no_crate_inject")
            unit.lint(Lint::DocAttributes, at,
                      "unknown `doc(test)` attribute `%.*s`",
                      static_cast<int>(word.size()), word.data());
        while (n < end && tokens[n].kind != TokenKind::Comma) {
            n++;
            if (tokens[n].kind == TokenKind::LeftParenthesis)
                n = closing(n);
        }
    }
}

/* at the ( */
void Parser::check_doc(Attributes &given)
{
    if (matching || failed || given.is_left_out)
        return;
    OwnedArray<DocUse> docs;
    for (const DocUse &before : given.docs)
        docs.push_back(before);
    const uint32_t end = closing(position);
    uint32_t n = position + 1;
    while (n < end) {
        const Token first = tokens[n];
        const std::string_view word = unit.text_at(first);
        const TokenKind behind = tokens[n + 1].kind;
        const uint32_t begins = n;
        uint32_t path = n;
        while (tokens[path + 1].kind == TokenKind::PathSeparator)
            path += 2;
        while (n < end && tokens[n].kind != TokenKind::Comma) {
            if (tokens[n].kind == TokenKind::LeftParenthesis)
                n = closing(n);
            n++;
        }
        const uint32_t stop = n;
        n++;
        if (first.kind != TokenKind::Identifier &&
            first.kind != TokenKind::Crate) {
            /* (a macro's fragment may be a name) */
            if (first.kind != TokenKind::OpenGroup)
                unit.lint(Lint::DocAttributes, first.at,
                          "expected this to be of the form `... = \"...\"`");
        } else if (path != begins) {
            unit.lint(Lint::DocAttributes, first.at, "unknown `doc` attribute");
        } else if (word == "alias" && behind == TokenKind::Equal) {
            if (tokens[begins + 2].kind != TokenKind::OpenGroup &&
                check_doc_alias(tokens[begins + 2]))
                docs.push_back({.kind = DocUse::Kind::Alias,
                                .at = tokens[begins + 2].at,
                                .text = Unit::string_of(tokens[begins + 2])});
        } else if (word == "alias" && behind == TokenKind::LeftParenthesis) {
            for (uint32_t k = begins + 2; k + 1 < stop; k += 2)
                if (check_doc_alias(tokens[k]))
                    docs.push_back({.kind = DocUse::Kind::Alias,
                                    .at = tokens[k].at,
                                    .text = Unit::string_of(tokens[k])});
        } else if (word == "alias") {
            refuse(first.at, nullptr,
                   "doc alias attribute expects a string `#[doc(alias = "
                   "\"a\")]` or a list of strings `#[doc(alias(\"a\", "
                   "\"b\"))]`");
        } else if (word == "keyword" && behind == TokenKind::Equal) {
            docs.push_back({.kind = DocUse::Kind::Keyword,
                            .at = first.at,
                            .text = Unit::string_of(tokens[begins + 2])});
        } else if (word == "inline") {
            docs.push_back({.kind = DocUse::Kind::Inline, .at = first.at});
        } else if (word == "no_inline") {
            docs.push_back({.kind = DocUse::Kind::NoInline, .at = first.at});
        } else if (word == "test") {
            check_doc_test(begins);
        } else if (word != "alias" && word != "keyword" &&
                   !is_choice(doc_words, word)) {
            unit.lint(Lint::DocAttributes, first.at,
                      "unknown `doc` attribute `%.*s`",
                      static_cast<int>(word.size()), word.data());
        }
    }
    given.docs = unit.pool.list(docs);
}

/* what an alias is refused on */
static const char *without_alias(uint64_t where)
{
    switch (where) {
    case place::ForeignModules:
        return "foreign module";
    case place::InherentImpls:
    case place::TraitImpls:
        return "implementation block";
    case place::Statements:
        return "statement";
    case place::Expressions:
        return "expression";
    case place::Arms:
        return "match arm";
    case place::Predicates:
        return "where predicate";
    default:
        return nullptr;
    }
}

/* from the item that they are on */
void Parser::check_docs(const List<DocUse> &docs, uint64_t where)
{
    uint32_t n = 0;
    while (at(TokenKind::Pub) && ahead(n).kind == TokenKind::Pub) {
        n++;
        if (ahead(n).kind == TokenKind::LeftParenthesis)
            n = closing(position + n) - position + 1;
        break;
    }
    Name name;
    if (where & (place::Types | place::Traits | place::Aliases |
                 place::Functions | place::Modules))
        name = ahead(n + 1).name;
    for (const DocUse &use : docs) {
        const bool is_alias = use.kind == DocUse::Kind::Alias;
        if (where == place::Crate && use.kind == DocUse::Kind::Alias)
            refuse(use.at, nullptr,
                   "`#![doc(alias = \"...\")]` isn't allowed as a crate-level "
                   "attribute");
        if (where == place::Crate && use.kind == DocUse::Kind::Keyword)
            refuse(use.at, nullptr,
                   "`#![doc(keyword = \"...\")]` isn't allowed as a "
                   "crate-level attribute");
        if (where == place::Crate)
            continue;
        if (const char *what = without_alias(where); what && is_alias)
            refuse(use.at, nullptr,
                   unit.joined("`#[doc(alias = \"...\")]` isn't allowed on ",
                               what, ""));
        if (is_alias && name && unit.intern(use.text) == name)
            refuse(use.at, nullptr,
                   unit.joined("`#[doc(alias = \"", use.text,
                               "\"]` is the same as the item's name"));
        for (const DocUse &before : docs) {
            if (&before == &use)
                break;
            if (is_alias && before.kind == use.kind && before.text == use.text)
                unit.lint(Lint::UnusedAttributes, use.at,
                          "doc alias is duplicated");
            if ((use.kind == DocUse::Kind::Inline &&
                 before.kind == DocUse::Kind::NoInline) ||
                (use.kind == DocUse::Kind::NoInline &&
                 before.kind == DocUse::Kind::Inline))
                refuse(before.at, nullptr,
                       "conflicting doc inlining attributes");
        }
        if (use.kind != DocUse::Kind::Keyword)
            continue;
        const bool is_module = where == place::Modules &&
                               ahead(n + 2).kind == TokenKind::LeftBrace;
        if (!is_module)
            refuse(use.at, nullptr,
                   "`#[doc(keyword = \"...\")]` should be used on modules");
        else if (ahead(n + 3).kind != TokenKind::RightBrace)
            refuse(use.at, nullptr,
                   "`#[doc(keyword = \"...\")]` should be used on empty "
                   "modules");
        else if (!is_keyword(unit.intern(use.text)))
            refuse(use.at, nullptr,
                   unit.joined("nonexistent keyword `", use.text,
                               "` used in `#[doc(keyword = \"...\")]`"));
    }
}

} // namespace rust

} // extern "C++"
