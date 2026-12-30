/*
 * configure.cpp: the tokens of an item as a derive's program is given them:
 * without the parts whose #[cfg] does not hold, and with the attributes of each
 * #[cfg_attr] that does; an attribute's program is given the item's own
 * attributes so, and what is in it as it is written.
 */
module;

#include <algorithm>
#include <stdint.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* one attribute, without its #[ ]: false: it leaves out what it is on.  A
   derive that ends at derived or before has been there already */
bool Parser::configure_attribute(uint32_t from, uint32_t end, uint32_t derived,
                                 const Token &hash, OwnedArray<Token> &out)
{
    uint32_t name = from;
    while (tokens[name].kind == TokenKind::OpenGroup)
        name++;
    const Token &t = tokens[name];
    const bool has_arguments =
        tokens[name + 1].kind == TokenKind::LeftParenthesis;
    const bool is_word = t.kind == TokenKind::Identifier && has_arguments;
    if (is_word && unit.is_named(t.name, "cfg")) {
        go_to(name + 2);
        return configuration();
    }
    if (is_word && unit.is_named(t.name, "cfg_attr")) {
        go_to(name + 2);
        const uint32_t close = closing(name + 1);
        if (!configuration())
            return true;
        bool is_there = true;
        while (position < close) {
            advance(); /* , */
            const uint32_t begins = position;
            while (position < close && !at(TokenKind::Comma))
                skip_tree();
            const uint32_t ends = position;
            if (ends == begins)
                break;
            if (!configure_attribute(begins, ends, derived, hash, out))
                is_there = false;
            go_to(ends);
        }
        return is_there;
    }
    OwnedArray<Token> *to = &out;
    if (is_word && name < derived &&
        (unit.is_named(t.name, "derive") ||
         unit.is_named(t.name, "derive_const")))
        to = derives_before;
    if (!to)
        return true;
    Token around = hash;
    around.kind = TokenKind::Hash;
    to->push_back(around);
    around.at.at += around.length;
    around.kind = TokenKind::LeftBracket;
    to->push_back(around);
    for (uint32_t i = from; i < end; i++)
        to->push_back(tokens[i]);
    around = tokens[end];
    around.kind = TokenKind::RightBracket;
    to->push_back(around);
    return true;
}

/* past the field, parameter, statement, arm or item that is next, with the
   comma behind it */
void Parser::skip_configured()
{
    if (at_item()) {
        skip_item();
        return;
    }
    const bool is_let = at(TokenKind::Let);
    bool is_value = false;
    while (!at(TokenKind::End) && !closes(current.kind)) {
        if (take(TokenKind::Comma) || take(TokenKind::Semicolon))
            return;
        is_value = is_value || at(TokenKind::FatArrow);
        /* (the comma in `Map<K, V>` does not end a field) */
        if (at(TokenKind::Less) && !is_value) {
            uint32_t angles = 0, n = position;
            for (; n < tokens.count; n++) {
                const TokenKind kind = tokens[n].kind;
                if (kind == TokenKind::Less)
                    angles++;
                else if (kind == TokenKind::Greater)
                    angles--;
                else if (kind == TokenKind::ShiftRight)
                    angles -= std::min(angles, 2U);
                else if (opens(kind))
                    n = closing(n);
                else if (kind == TokenKind::Semicolon || closes(kind) ||
                         kind == TokenKind::End)
                    break;
                if (!angles)
                    break;
            }
            if (!angles) {
                go_to(n + 1);
                continue;
            }
        }
        const bool is_block = at(TokenKind::LeftBrace);
        skip_tree();
        if (is_block && !is_let && !at(TokenKind::FatArrow) &&
            !at(TokenKind::Else)) {
            take(TokenKind::Comma);
            return;
        }
    }
}

/* the tokens up to end, without the attribute that has them */
void Parser::configure(uint32_t end, const AttributeMacro &by,
                       OwnedArray<Token> &out)
{
    const bool is_whole = by.use == MacroRule::Use::Derive;
    uint32_t derived = by.from;
    if (is_whole)
        derived = by.to;
    unit.quiet++;
    while (position < end) {
        const uint32_t before = out.size();
        bool has_attributes = false, is_there = true;
        if (before && at(TokenKind::Hash)) {
            /* (what follows may go) */
            Token &last = out[before - 1];
            const bool is_joint = touches(last, current);
            last.spacing = Spacing::Alone;
            if (is_joint)
                last.spacing = Spacing::Joint;
        }
        while (at(TokenKind::Hash) && ahead(1).kind == TokenKind::LeftBracket) {
            const uint32_t from = position + 2, close = closing(position + 1);
            has_attributes = true;
            if (is_whole || position != by.from)
                is_there = configure_attribute(from, close, derived,
                                               tokens[position], out) &&
                           is_there;
            go_to(close + 1);
        }
        if (!is_there) {
            out.resize(before);
            skip_configured();
            continue;
        }
        if (!is_whole) {
            for (; position < end; advance())
                out.push_back(current);
            break;
        }
        if (has_attributes)
            continue;
        /* (what a macro is given is not looked into) */
        uint32_t until = position + 1;
        if (at(TokenKind::Identifier) && ahead(1).kind == TokenKind::Not) {
            uint32_t open = position + 2;
            if (tokens[open].kind == TokenKind::Identifier)
                open++;
            if (opens(tokens[open].kind))
                until = closing(open) + 1;
        }
        for (; position < until; advance())
            out.push_back(current);
    }
    unit.quiet--;
}

} // namespace rust

} // extern "C++"
