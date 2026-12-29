/*
 * unreachable.cpp: the lint unreachable_code, by rustc's rules: what is behind
 * an expression that never ends normally.  They follow the source and not the
 * flow graph: a block, a condition and an arm are judged each on its own, and
 * of all that is behind one such expression only the first is reported.
 */
module;

#include <algorithm>
#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

using Kind = Expression::Kind;

/* whether what comes next is reached; Reported: no, and it has been said */
enum class Reach : uint8_t { Yes, No, Reported };

class ReachCheck
{
  public:
    explicit ReachCheck(Unit &of) : unit(of)
    {
    }
    void body(Expression *e);

  private:
    void after(Reach reached)
    {
        now = std::max(now, reached);
    }
    void require(Location at, const char *what);
    /* is_read: its value is used, not only the place */
    void expression(Expression *e, bool is_read = true);
    void parts(Expression *e);
    void block(const Block *b);
    void statement(const Statement &s);
    void branches(Expression *e);
    void loop(Expression *e);
    void match(Expression *e);
    void labeled(Expression *e);
    bool is_left(const Expression *loop) const;

    Unit &unit;
    Reach now = Reach::Yes;
    OwnedArray<const Expression *> left; /* loops that a break leaves */
};

void ReachCheck::require(Location at, const char *what)
{
    if (now != Reach::No)
        return;
    now = Reach::Reported;
    unit.lint(Lint::UnreachableCode, at, "unreachable %s", what);
}

bool ReachCheck::is_left(const Expression *loop) const
{
    bool found = false;
    for (const Expression *e : left)
        found = found || e == loop;
    return found;
}

void ReachCheck::statement(const Statement &s)
{
    if (!s.value && !s.pattern)
        return;
    require(s.at, "statement");
    const Reach before = std::exchange(now, Reach::Yes);
    if (s.value) {
        const bool is_dropped = s.pattern &&
                                s.pattern->kind == Pattern::Kind::Wildcard &&
                                !s.pattern->is_never;
        expression(s.value, !is_dropped);
    }
    if (s.pattern && matches_nothing(*s.pattern))
        after(Reach::No);
    if (s.otherwise) {
        const Reach bound = now;
        block(s.otherwise);
        now = bound;
    }
    after(before);
}

void ReachCheck::block(const Block *b)
{
    for (uint32_t i = 0; i < b->statements.count; i++) {
        /* (`let ! = a;` has an endless loop behind it) */
        const bool is_made = i && b->statements[i - 1].pattern &&
                             matches_nothing(*b->statements[i - 1].pattern);
        if (!is_made)
            statement(b->statements[i]);
    }
    if (b->tail)
        expression(b->tail);
}

void ReachCheck::branches(Expression *e)
{
    expression(e->left);
    require(e->third->at, "block in `if` or `while` expression");
    const Reach condition = std::exchange(now, Reach::Yes);
    expression(e->third);
    const Reach first = std::exchange(now, Reach::Yes);
    if (e->right)
        expression(e->right);
    now = std::max(condition, std::min(first, now));
}

void ReachCheck::loop(Expression *e)
{
    if (e->kind == Kind::For) {
        expression(e->left);
        require(e->left->at, "call");
        const Reach head = std::exchange(now, Reach::Yes);
        block(e->block);
        now = head;
        return;
    }
    if (e->kind == Kind::While) {
        expression(e->left);
        require(e->block->at, "block in `if` or `while` expression");
        now = Reach::Yes;
    }
    block(e->block);
    if (e->kind == Kind::While || is_left(e))
        now = Reach::Yes;
    else
        after(Reach::No);
}

/* 'a: { } and `try { }`: a loop that its last break leaves */
void ReachCheck::labeled(Expression *e)
{
    const Expression *leaves = e->block->tail;
    if (e->block->statements.count || !leaves || leaves->kind != Kind::Break ||
        !leaves->left) {
        block(e->block);
    } else {
        Expression *value = leaves->left;
        if (e->is_try_block && value->kind == Kind::Call)
            value = value->items[0];
        expression(value);
    }
    if (is_left(e))
        now = Reach::Yes;
}

void ReachCheck::match(Expression *e)
{
    expression(e->left, !e->arms.empty());
    if (e->arms.empty()) {
        after(Reach::No);
        return;
    }
    if (e->is_if)
        require(e->arms[0].body->at, "block in `if` or `while` expression");
    for (const Arm &arm : e->arms)
        require(arm.pattern->at, "arm");
    const Reach head = now;
    Reach all = Reach::Reported;
    for (const Arm &arm : e->arms) {
        now = Reach::Yes;
        if (arm.guard) {
            expression(arm.guard);
        }
        expression(arm.body);
        all = std::min(all, now);
    }
    if (all != Reach::Yes && !e->is_if)
        all = Reach::No;
    now = std::max(head, all);
}

void ReachCheck::parts(Expression *e)
{
    switch (e->kind) {
    case Kind::Block:
        block(e->block);
        return;
    case Kind::If:
        branches(e);
        return;
    case Kind::Loop:
        if (e->is_labeled_block) {
            labeled(e);
            return;
        }
        loop(e);
        return;
    case Kind::While:
    case Kind::For:
        loop(e);
        return;
    case Kind::Match:
        match(e);
        return;
    case Kind::LogicalAnd:
    case Kind::LogicalOr: {
        expression(e->left);
        const Reach first = now;
        expression(e->right);
        now = first;
        return;
    }
    case Kind::Closure:
    case Kind::Constant:
        body(e->left);
        return;
    case Kind::Struct:
        for (const FieldValue &f : e->fields)
            expression(f.value);
        if (e->left)
            expression(e->left);
        return;
    case Kind::Break:
        if (e->loop)
            left.push_back(e->loop);
        break;
    default:
        break;
    }
    const bool uses_place = e->kind == Kind::Borrow || e->kind == Kind::Field ||
                            e->kind == Kind::Assign || e->kind == Kind::Let;
    if (e->left)
        expression(e->left, !uses_place);
    if (e->right)
        expression(e->right);
    if (e->third)
        expression(e->third);
    /* (closures are looked at last) */
    for (Expression *item : e->items)
        if (item->kind != Kind::Closure)
            expression(item);
    for (Expression *item : e->items)
        if (item->kind == Kind::Closure)
            expression(item);
    if (e->kind == Kind::Try && e->loop)
        left.push_back(e->loop);
}

void ReachCheck::expression(Expression *e, bool is_read)
{
    require(e->at, "expression");
    const Reach before = std::exchange(now, Reach::Yes);
    parts(e);
    switch (e->kind) {
    case Kind::Block:
    case Kind::If:
    case Kind::Let:
    case Kind::Loop:
    case Kind::While:
    case Kind::For:
    case Kind::Match:
    case Kind::Try:
    case Kind::Await:
        break;
    case Kind::Call:
        require(e->at, "call");
        break;
    case Kind::MethodCall:
        require(e->name_at, "call");
        break;
    case Kind::Cast:
        /* (`return as u32` says of what type it is: nothing is told) */
        if (now == Reach::No && e->left->type &&
            TypeTable::known(e->left->type)->is(Type::Kind::Never))
            now = Reach::Reported;
        require(e->at, "expression");
        break;
    default:
        require(e->at, "expression");
        break;
    }
    const bool is_place = e->kind == Kind::Path || e->kind == Kind::Field ||
                          e->kind == Kind::Index ||
                          e->kind == Kind::Dereference;
    if (e->type && TypeTable::known(e->type)->is(Type::Kind::Never) &&
        (is_read || !is_place))
        after(Reach::No);
    after(before);
}

void ReachCheck::body(Expression *e)
{
    const Reach outer = std::exchange(now, Reach::Yes);
    if (e->kind == Kind::Block)
        block(e->block);
    else
        expression(e);
    now = outer;
}

} // namespace

void check_reachable(Unit &unit, const FlowBody &body)
{
    if (unit.lint_ranges.empty())
        return;
    ReachCheck check(unit);
    if (body.value)
        check.body(body.value);
    if (!body.function || !body.function->body)
        return;
    Expression whole;
    whole.kind = Kind::Block;
    whole.block = body.function->body;
    check.body(&whole);
}

} // namespace rust

} // extern "C++"
