/*
 * unused-parentheses.cpp: the lint unused_parens: parentheses around all of a
 * value, pattern or type that say nothing.
 */
module;

#include <stdint.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* what begins a statement of its own, if nothing is around it */
static bool is_like_block(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Block:
    case Expression::Kind::If:
    case Expression::Kind::While:
    case Expression::Kind::Loop:
    case Expression::Kind::For:
    case Expression::Kind::Match:
    case Expression::Kind::Constant:
        return true;
    default:
        return false;
    }
}

/* ({ a } + 1): without them, `{ a }` is a statement */
static bool starts_as_statement(const Expression &e)
{
    const Expression *first = &e;
    for (;;) {
        switch (first->kind) {
        case Expression::Kind::Binary:
        case Expression::Kind::LogicalAnd:
        case Expression::Kind::LogicalOr:
        case Expression::Kind::Assign:
        case Expression::Kind::CompoundAssign:
        case Expression::Kind::Call:
        case Expression::Kind::Cast:
        case Expression::Kind::Index:
            first = first->left;
            break;
        default:
            return false;
        }
        if (!first || first->is_parenthesized)
            return false;
        if (is_like_block(*first))
            return true;
    }
}

/* A { } that nothing is around: a block could not follow it */
static bool has_bare_struct(const Expression *e, bool is_whole)
{
    if (!e || (!is_whole && e->is_parenthesized))
        return false;
    switch (e->kind) {
    case Expression::Kind::Struct:
        return true;
    case Expression::Kind::Binary:
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr:
    case Expression::Kind::Assign:
    case Expression::Kind::CompoundAssign:
        return has_bare_struct(e->left, false) ||
               has_bare_struct(e->right, false);
    case Expression::Kind::Borrow:
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
    case Expression::Kind::Dereference:
    case Expression::Kind::Cast:
    case Expression::Kind::Field:
    case Expression::Kind::Index:
    case Expression::Kind::MethodCall:
    case Expression::Kind::Await:
        return has_bare_struct(e->left, false);
    default:
        return false;
    }
}

/* whether the `{` behind it would be a part of it, as in `if (return) { }` */
static bool takes_block(const Expression &e)
{
    const Expression *last = &e;
    while (last) {
        switch (last->kind) {
        case Expression::Kind::Borrow:
        case Expression::Kind::Negate:
        case Expression::Kind::Not:
        case Expression::Kind::Dereference:
            last = last->left;
            break;
        case Expression::Kind::Binary:
        case Expression::Kind::LogicalAnd:
        case Expression::Kind::LogicalOr:
        case Expression::Kind::Assign:
        case Expression::Kind::CompoundAssign:
            last = last->right;
            break;
        case Expression::Kind::Range:
            if (!last->right || last->right->kind == Expression::Kind::Block)
                return true;
            last = last->right;
            break;
        case Expression::Kind::Break:
            if (last->name || (!last->left && last != &e))
                return true;
            last = last->left;
            if (last && last->kind == Expression::Kind::Block &&
                !last->is_parenthesized)
                return true;
            break;
        case Expression::Kind::Return:
            if (!last->left)
                return true;
            last = last->left;
            break;
        case Expression::Kind::Yield:
        case Expression::Kind::Closure:
            return true;
        default:
            return false;
        }
        if (last && last->is_parenthesized)
            return false;
    }
    return false;
}

/* e, whose tokens begin at `from` and end before the current one */
void Parser::check_parentheses(uint32_t from, const Expression *e, Enclosed as)
{
    if (tokens[from].kind != TokenKind::LeftParenthesis &&
        tokens[from].kind != TokenKind::OpenGroup)
        return;
    if (matching || failed || !e || !unit.has_levels || !position)
        return;
    /* (attributes are only written on what has them) */
    if (from && tokens[from - 1].kind == TokenKind::RightBracket)
        return;
    uint32_t to = position - 1;
    while (tokens[from].kind == TokenKind::OpenGroup && closing(from) == to) {
        from++;
        to--;
    }
    if (tokens[from].kind != TokenKind::LeftParenthesis ||
        tokens[from].at.expansion || closing(from) != to)
        return;
    const bool is_twice = tokens[from + 1].kind == TokenKind::LeftParenthesis &&
                          closing(from + 1) == to - 1;
    if (!e->is_parenthesized)
        return;
    const char *what = "assigned value";
    bool is_before_block = false;
    switch (as) {
    case Enclosed::Assigned:
        break;
    case Enclosed::AssignedOrElse:
        if (tokens[to - 1].kind == TokenKind::RightBrace && !is_twice)
            return;
        break;
    case Enclosed::Argument:
        what = "function argument";
        break;
    case Enclosed::MethodArgument:
        what = "method argument";
        break;
    case Enclosed::Index:
        what = "index expression";
        break;
    case Enclosed::Returned:
        what = "`return` value";
        break;
    case Enclosed::Broken:
        what = "`break` value";
        break;
    case Enclosed::BlockValue:
        what = "block return value";
        break;
    case Enclosed::ArmValue:
        what = "match arm expression";
        break;
    case Enclosed::ClosureBody:
        what = "closure body";
        break;
    case Enclosed::Condition:
        what = "`if` condition";
        is_before_block = true;
        break;
    case Enclosed::WhileCondition:
        what = "`while` condition";
        is_before_block = true;
        break;
    case Enclosed::Iterated:
        what = "`for` iterator expression";
        is_before_block = true;
        break;
    case Enclosed::Matched:
        what = "`match` scrutinee expression";
        is_before_block = true;
        break;
    case Enclosed::LetValue:
        what = "`let` scrutinee expression";
        is_before_block = true;
        if (!is_twice && (e->kind == Expression::Kind::LogicalAnd ||
                          e->kind == Expression::Kind::LogicalOr))
            return;
        break;
    }
    if (!is_twice) {
        if (e->kind == Expression::Kind::Yield && as != Enclosed::BlockValue)
            return;
        if (e->kind == Expression::Kind::Borrow && e->is_raw)
            return;
        /* (`return (_ = 1)`, and those that are made a block) */
        if ((as == Enclosed::Returned || as == Enclosed::Broken ||
             is_before_block) &&
            (e->kind == Expression::Kind::Assign ||
             (e->kind == Expression::Kind::Block && !e->is_unsafe &&
              tokens[from + 1].kind != TokenKind::LeftBrace)))
            return;
        if (e->kind == Expression::Kind::Let || starts_as_statement(*e))
            return;
        if (is_before_block && (has_bare_struct(e, true) || takes_block(*e)))
            return;
    }
    unit.lint(Lint::UnusedParentheses, tokens[from].at,
              "unnecessary parentheses around %s", what);
}

/* `(p)`, which begins at the token `from`: to `&` and `@`, an | b is not all of
   what is behind them */
void Parser::check_parentheses(uint32_t from, const Pattern &p,
                               const PatternPlace &in)
{
    if (matching || !unit.has_levels || tokens[from].at.expansion)
        return;
    switch (p.kind) {
    case Pattern::Kind::Range:
        return;
    case Pattern::Kind::Or:
        if (in.keeps_alternatives)
            return;
        break;
    case Pattern::Kind::Binding:
        if (in.keeps_mutable && tokens[from + 1].kind == TokenKind::Mut)
            return;
        break;
    default:
        break;
    }
    unit.lint(Lint::UnusedParentheses, tokens[from].at,
              "unnecessary parentheses around pattern");
}

/* the same for a type */
void Parser::check_parentheses(uint32_t from)
{
    if (matching || !unit.has_levels || tokens[from].at.expansion)
        return;
    /* (what a `+` may go on with; `a as (T) < b`) */
    switch (tokens[from + 1].kind) {
    case TokenKind::Dyn:
    case TokenKind::Impl:
    case TokenKind::Fn:
    case TokenKind::For:
    case TokenKind::Unsafe:
    case TokenKind::Extern:
    case TokenKind::Question:
    case TokenKind::Lifetime:
        return;
    default:
        break;
    }
    if (at(TokenKind::Less) || at(TokenKind::ShiftLeft) || at(TokenKind::Plus))
        return;
    unit.lint(Lint::UnusedParentheses, tokens[from].at,
              "unnecessary parentheses around type");
}

} // namespace rust

} // extern "C++"
