/*
 * parse-assignments.cpp: `(a, b) = e`, read as the `let` and the assignments
 * that it stands for (reference.expressions.assignment.destructure):
 *
 *     { let (v0, v1) = e; a = v0; b = v1; }
 *
 * v0 and v1 are names that no program can write.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* _ */
static bool is_underscore(const Unit &unit, const Expression &e)
{
    return e.kind == Expression::Kind::Path && !e.path->of &&
           !e.path->is_global && e.path->segments.count == 1 &&
           unit.is_named(e.path->last().name, "_");
}

/* `..` */
static bool is_rest(const Expression &e)
{
    return e.kind == Expression::Kind::Range && !e.left && !e.right &&
           !e.is_inclusive;
}

/* whether e to the left of `=` is a pattern, not one place */
static bool is_destructured(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Tuple:
    case Expression::Kind::Array:
    case Expression::Kind::Struct:
        return true;
    case Expression::Kind::Call:
        return e.left->kind == Expression::Kind::Path;
    case Expression::Kind::Range:
        /* ((..): a tuple of any elements) */
        return is_rest(e) && e.is_parenthesized;
    default:
        return false;
    }
}

/* the operands of a tuple, an array or a call as p's fields */
void Parser::assigned_fields(Pattern *p, List<Expression *> operands,
                             OwnedArray<Statement> &out)
{
    OwnedArray<FieldPattern> fields;
    size_t before_rest = 0;
    for (Expression *e : operands) {
        if (is_rest(*e) && !e->is_parenthesized) {
            if (p->has_rest)
                unit.error(e->at, nullptr,
                           "`..` can only be used once per pattern");
            p->has_rest = true;
            before_rest = fields.size();
            continue;
        }
        FieldPattern f;
        f.at = e->at;
        f.position = fields.size();
        f.pattern = assigned_pattern(e, out);
        fields.push_back(f);
    }
    if (p->has_rest)
        for (size_t i = before_rest; i < fields.size(); i++)
            fields[i].from_end = static_cast<uint32_t>(fields.size() - i);
    p->fields = unit.pool.list(fields);
}

/* the pattern that e is to the left of `=`; out gets the assignments to the
   places in it, from left to right */
Pattern *Parser::assigned_pattern(Expression *e, OwnedArray<Statement> &out)
{
    auto *p = unit.pool.make<Pattern>();
    p->at = e->at;
    p->is_assigned = true;
    constexpr uint32_t deepest = 200;
    if (inner_depth > deepest || port::stack_guard_low()) {
        unsupported("a pattern nested this deep");
        return p;
    }
    if (is_underscore(unit, *e))
        return p;
    if (!is_destructured(*e)) {
        std::array<char, 24> text{};
        const int length =
            snprintf(text.data(), text.size(), "value %u", out.size());
        p->kind = Pattern::Kind::Binding;
        p->name_at = e->at;
        p->name = unit.intern(unit.pool.text(
            text.data(), static_cast<size_t>(length), "", 0, ""));
        Statement s;
        s.at = e->at;
        s.has_semicolon = true;
        s.value = make(Expression::Kind::Assign, e->at);
        s.value->left = e;
        s.value->right = name_expression(p->name, e->at);
        out.push_back(s);
        return p;
    }
    inner_depth++;
    switch (e->kind) {
    case Expression::Kind::Array:
        p->kind = Pattern::Kind::Slice;
        assigned_fields(p, e->items, out);
        break;
    case Expression::Kind::Call:
        p->kind = Pattern::Kind::TupleStruct;
        p->path = e->left->path;
        assigned_fields(p, e->items, out);
        break;
    case Expression::Kind::Struct: {
        p->kind = Pattern::Kind::Struct;
        p->path = e->path;
        p->has_rest = e->has_rest || e->left;
        if (e->left)
            unit.error(e->left->at, nullptr,
                       "functional record updates are not allowed in "
                       "destructuring assignments");
        OwnedArray<FieldPattern> fields;
        for (const FieldValue &given : e->fields) {
            FieldPattern f;
            f.name = given.name;
            f.at = given.at;
            f.pattern = assigned_pattern(given.value, out);
            fields.push_back(f);
        }
        p->fields = unit.pool.list(fields);
        break;
    }
    case Expression::Kind::Range:
        p->kind = Pattern::Kind::Tuple;
        p->has_rest = true;
        break;
    default:
        p->kind = Pattern::Kind::Tuple;
        assigned_fields(p, e->items, out);
        break;
    }
    inner_depth--;
    return p;
}

/* e, an assignment, or the block it stands for */
Expression *Parser::assignment(Expression *e)
{
    if (e->kind != Expression::Kind::Assign || matching || failed)
        return e;
    /* (`_ = a` does not move a) */
    if (!is_destructured(*e->left) && !is_underscore(unit, *e->left))
        return e;
    OwnedArray<Statement> assignments, statements;
    Statement let;
    let.at = e->left->at;
    let.has_semicolon = true;
    let.pattern = assigned_pattern(e->left, assignments);
    let.value = e->right;
    statements.push_back(let);
    for (const Statement &s : assignments)
        statements.push_back(s);
    Expression *made = make(Expression::Kind::Block, e->at);
    /* (it needs a ; after it, as the assignment does) */
    made->is_parenthesized = true;
    made->block = unit.pool.make<Block>();
    made->block->at = e->at;
    made->block->scope = unit.pool.make<Module>();
    made->block->scope->at = e->at;
    made->block->scope->parent = scope;
    made->block->scope->in_core = scope->in_core;
    made->block->scope->is_block = true;
    made->block->scope->edition = scope->edition;
    made->block->statements = unit.pool.list(statements);
    return made;
}

} // namespace rust

} // extern "C++"
