/*
 * parse-attribute-macros.cpp: macro_rules! with `attr` and `derive` rules
 * (RFC 3697, RFC 3698): #[name(...)] and #[derive(name)], which are given the
 * tokens of the item behind them.
 */
module;

#include <stdint.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* the macro the path here names, past it, if it has a rule for the use; else
   null, and nothing is read */
const MacroRules *Parser::attribute_macro(MacroRule::Use use)
{
    if (!unit.has_attribute_macros ||
        (!at(TokenKind::OpenGroup) && !at(TokenKind::Identifier) &&
         !at(TokenKind::PathSeparator) && !at(TokenKind::Crate) &&
         !at(TokenKind::SelfValue) && !at(TokenKind::Super)))
        return nullptr;
    const Stream before = here();
    const MacroRules *m = nullptr;
    if (at(TokenKind::Identifier) &&
        ahead(1).kind != TokenKind::PathSeparator) {
        /* (not of the pool: each line of a doc comment is #[doc = ""]) */
        PathSegment one{.name = current.name, .at = current.at};
        const Path name{.at = current.at,
                        .scope = scope,
                        .segments = {.items = &one, .count = 1}};
        m = find_macro(unit, name, textual);
        advance();
    } else {
        const Path *name = path(true);
        if (!failed)
            m = find_macro(unit, *name, textual);
    }
    if (m && m->program && m->use == use)
        return m;
    if (m)
        for (const MacroRule &rule : m->rules)
            if (rule.use == use)
                return m;
    go_back(before);
    return nullptr;
}

/* whether one of what given derives has an attribute of the name */
bool Parser::is_helper(const Attributes &given, Name name) const
{
    for (const Name one : helpers)
        if (one == name)
            return true;
    for (const AttributeMacro &by : given.derived_by)
        for (const Name one : by.macro->helpers)
            if (one == name)
                return true;
    return false;
}

/* at an attribute, without its #[ ]: whether it is a macro's.  A second one is
   among the tokens that the first is given */
bool Parser::item_attribute(Attributes &given)
{
    AttributeMacro made;
    made.at = current.at;
    made.macro = attribute_macro(MacroRule::Use::Attribute);
    if (!made.macro)
        return false;
    if (opens(current.kind)) {
        OwnedArray<Token> arguments;
        const uint32_t end = closing(position);
        for (uint32_t i = position + 1; i < end; i++)
            arguments.push_back(tokens[i]);
        made.arguments = unit.pool.list(arguments);
        skip_tree();
    }
    if (!given.macro.macro)
        given.macro = made;
    return true;
}

/* the name of the struct, enum or union that is an item of the tokens, and
   where it begins, behind its attributes */
struct TypeItem {
    Name name;
    uint32_t begins = 0;
};

/* the next one from `at` on, which it goes past */
static TypeItem next_type(const Unit &unit, const List<Token> &of, uint32_t &at)
{
    uint32_t nested = 0, visible = 0;
    bool is_visible = false;
    for (; at < of.count; at++) {
        const Token &t = of[at];
        if (opens(t.kind))
            nested++;
        else if (closes(t.kind) && nested)
            nested--;
        else if (nested)
            continue;
        if (t.kind == TokenKind::Pub) {
            is_visible = true;
            visible = at;
            continue;
        }
        const bool is_type =
            t.kind == TokenKind::Struct || t.kind == TokenKind::Enum ||
            (t.kind == TokenKind::Identifier && unit.is_named(t.name, "union"));
        if (!nested && is_type && at + 1 < of.count &&
            of[at + 1].kind == TokenKind::Identifier) {
            TypeItem found{.name = of[at + 1].name, .begins = at};
            if (is_visible)
                found.begins = visible;
            at += 2;
            return found;
        }
        if (t.kind == TokenKind::Semicolon || t.kind == TokenKind::RightBrace)
            is_visible = false;
    }
    return {};
}

/* what derives is expanded before the macros behind it, which are not shown it.
   Here it is put back on the type that the macro made of the item */
void Parser::restore_derives(const List<Token> &item, const List<Token> &given,
                             OwnedArray<Token> &made)
{
    /* (the delimiter that begins a call is not closed) */
    uint32_t at = 1;
    const TypeItem of = next_type(unit, item, at);
    if (!of.name || given.empty())
        return;
    const List<Token> all = unit.text(made);
    at = 0;
    TypeItem found = next_type(unit, all, at);
    while (found.name && found.name != of.name)
        found = next_type(unit, all, at);
    if (!found.name)
        return;
    made.clear();
    for (uint32_t i = 0; i < all.count; i++) {
        if (i == found.begins)
            for (const Token &t : given)
                made.push_back(t);
        made.push_back(all[i]);
    }
}

/* at an item with an attribute that is a macro's, or behind one that derives
   by it: at the first token the call becomes.  outside: what follows the
   item.  false: it cannot be expanded, which is reported */
bool Parser::enter_attribute(const Attributes &given, const AttributeMacro &by,
                             Stream &outside)
{
    const bool is_derive = by.use == MacroRule::Use::Derive;
    if (!is_derive) {
        const bool was_matching = matching;
        matching = true;
        skip_item();
        matching = was_matching;
    }
    OwnedArray<Token> call;
    Token delimiter = tokens[by.from];
    delimiter.at = by.at;
    delimiter.kind = TokenKind::LeftParenthesis;
    call.push_back(delimiter); /* (expand_rules() begins behind one) */
    if (!is_derive) {
        call.push_back(delimiter);
        for (const Token &t : by.arguments)
            call.push_back(t);
        delimiter.kind = TokenKind::RightParenthesis;
        call.push_back(delimiter);
    }
    outside = here();
    const uint32_t end = position;
    go_to(given.begins);
    OwnedArray<Token> before;
    if (!is_derive)
        derives_before = &before;
    configure(end, by, call);
    derives_before = nullptr;
    go_back(outside);
    delimiter.kind = TokenKind::End;
    call.push_back(delimiter);
    tokens = unit.text(call);
    go_to(0);
    OwnedArray<Token> made;
    if (!expand_rules(*by.macro, by.use, tokens.count - 1, by.at, made)) {
        go_back(outside);
        return false;
    }
    restore_derives(tokens, unit.pool.list(before), made);
    tokens = unit.text(made);
    go_to(0);
    nest();
    return true;
}

/* an item with its attributes, and what macros make of it */
void Parser::attributed_item()
{
    if (has_later_derive()) {
        read_later({.kind = UnreadBody::Kind::Items});
        while (take(TokenKind::Hash))
            skip_tree();
        skip_item();
        return;
    }
    const List<Name> outside = helpers;
    item_with(attributes(Around::Module));
    helpers = outside;
}

void Parser::item_with(const Attributes &given)
{
    Stream outside;
    if (given.is_left_out || matching) {
        item(given);
        return;
    }
    if (given.macro.macro) {
        if (!enter_attribute(given, given.macro, outside))
            return;
        while (!at(TokenKind::End))
            attributed_item();
        leave(outside);
        return;
    }
    item(given);
    for (const AttributeMacro &by : given.derived_by) {
        if (failed || !enter_attribute(given, by, outside))
            return;
        while (!at(TokenKind::End))
            attributed_item();
        leave(outside);
    }
}

} // namespace rust

} // extern "C++"
