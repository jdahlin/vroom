/* recover.cpp - what is read behind a syntax error, as rustc does it: the rest
 * of a block, a list in parentheses or the arms of a match is left out, and
 * all that is outside goes on. */
module;

#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* (what is only tried, or the library's, ends with its first error) */
bool Parser::recovers() const
{
    return !unit.has_conflict && !unit.quiet && !matching && !lenient &&
           !may_be_refused && !scope->in_core;
}

/* an error that a mark of a merge explains, <<<<<<< at the begin of a line, is
   said there, and is the last one */
bool Parser::refuse_conflict()
{
    /* (once for each text: there may be an error on each line) */
    if (!recovers() || unit.without_conflict == tokens.items)
        return false;
    unit.without_conflict = tokens.items;
    for (uint32_t i = 0; i + 3 < tokens.count; i++) {
        const Token &first = tokens[i], &last = tokens[i + 3];
        if (first.kind != TokenKind::ShiftLeft || first.at.expansion ||
            tokens[i + 1].kind != TokenKind::ShiftLeft ||
            tokens[i + 2].kind != TokenKind::ShiftLeft ||
            last.kind != TokenKind::Less || last.at.at != first.at.at + 6 ||
            unit.place_of(first.at).column != 1)
            continue;
        unit.error(first.at, nullptr, "encountered diff marker");
        unit.is_cut = unit.has_conflict = true;
        return true;
    }
    return false;
}

/* behind an error in what `open` is at the delimiter of: at the one that closes
   it.  false: there was none, or it is that of all around too */
bool Parser::resume(const Stream &open)
{
    if (!failed || !recovers())
        return false;
    failed = false;
    go_back(open);
    go_to(closing(position));
    return true;
}

/* the same, behind it */
bool Parser::resume_behind(const Stream &open)
{
    if (!resume(open))
        return false;
    advance();
    return true;
}

/* behind an element of a list: whether another one is next.  A comma that is
   missing before what can only be one is an error of its own */
bool Parser::list_goes_on(TokenKind end)
{
    if (take(TokenKind::Comma))
        return true;
    if (failed || at(end) || !recovers())
        return false;
    switch (current.kind) {
    case TokenKind::Identifier:
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::Character:
        break;
    default:
        return false;
    }
    const std::string_view found = unit.text_at(current);
    unit.error(current.at, nullptr, "expected `,` or `%s`, found `%.*s`",
               token_spelling(end), static_cast<int>(found.size()),
               found.data());
    return true;
}

Expression *Parser::wrong_expression(Location where)
{
    Expression *e = make(Expression::Kind::Tuple, where);
    e->is_wrong = true;
    return e;
}

/* what cannot go on with an expression: it may begin a statement */
static bool begins_statement(TokenKind kind)
{
    switch (kind) {
    case TokenKind::Dot:
    case TokenKind::Comma:
    case TokenKind::Colon:
    case TokenKind::Equal:
    case TokenKind::EqualEqual:
    case TokenKind::FatArrow:
    case TokenKind::Arrow:
    case TokenKind::Else:
    case TokenKind::In:
    case TokenKind::As:
    case TokenKind::Where:
    case TokenKind::Question:
    case TokenKind::RightParenthesis:
    case TokenKind::RightBracket:
    case TokenKind::CloseGroup:
    case TokenKind::End:
        return false;
    default:
        return true;
    }
}

/* a ; is not there, but the next line begins with what may be behind one */
bool Parser::takes_missing_semicolon()
{
    if (failed || !recovers() || !position)
        return false;
    const Token &last = tokens[position - 1];
    const Location end{.at = last.at.at + last.length,
                       .expansion = last.at.expansion};
    if (last.at.expansion || current.at.expansion ||
        unit.place_of(end).line >= unit.place_of(current.at).line)
        return false;
    const TokenKind after = ahead(1).kind;
    const bool is_other = at(TokenKind::Comma) || at(TokenKind::Colon);
    if (is_other && last.kind != TokenKind::RightParenthesis &&
        after != TokenKind::Colon && begins_statement(after)) {
        unit.error(current.at, nullptr, "expected `;`, found `%s`",
                   token_spelling(current.kind));
        advance();
        return true;
    }
    if (!begins_statement(current.kind))
        return false;
    const std::string_view found = unit.text_at(current);
    unit.error(end, nullptr, "expected `;`, found `%.*s`",
               static_cast<int>(found.size()), found.data());
    return true;
}

} // namespace rust

} // extern "C++"
