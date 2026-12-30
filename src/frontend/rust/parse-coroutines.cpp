/*
 * parse-coroutines.cpp: `async`, `gen` and `yield`
 * (reference.expressions.block.async, reference.items.fn.async).  A block that
 * can stop is a closure without parameters that nothing calls; a function
 * that returns one has it as its body.
 */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <utility>

module rust;

import :internal;

extern "C++" {

namespace rust
{

bool Parser::at_word_token(uint32_t n, const char *word) const
{
    return ahead(n).kind == TokenKind::Identifier &&
           unit.is_named(ahead(n).name, word);
}

/* `async`, `gen` or `async gen`, before a function or a block.  (gen is a
   word of 2024's) */
Coroutine Parser::coroutine_word()
{
    const bool is_async = take(TokenKind::Async);
    if (at_word("gen") && scope->edition >= 2024 &&
        ahead(1).kind != TokenKind::Not) {
        gate(current.at, "gen_blocks", "gen blocks are experimental");
        advance();
        if (is_async)
            return Coroutine::AsyncGen;
        return Coroutine::Gen;
    }
    if (is_async)
        return Coroutine::Async;
    return Coroutine::None;
}

bool Parser::at_coroutine_block() const
{
    if (!at_word("gen") || scope->edition < 2024)
        return false;
    const TokenKind after = ahead(1).kind;
    return (after == TokenKind::LeftBrace && !no_struct) ||
           ((after == TokenKind::Move || after == TokenKind::Use) &&
            ahead(2).kind == TokenKind::LeftBrace);
}

/* reference.expressions.closure.async: a call of it makes one that has what
   the call gives.  e: the coroutine */
Expression *Parser::coroutine_closure(Expression *e)
{
    /* (behind what it moves in) */
    Expression *whole = closure(), *around = whole;
    if (whole->kind == Expression::Kind::Block)
        around = whole->block->tail;
    calls_make(around, e);
    return whole;
}

/* a call of around makes e, whose body around's was */
void Parser::calls_make(Expression *around, Expression *e)
{
    if (around->coroutine != Coroutine::None &&
        around->coroutine != Coroutine::Yielding)
        unsupported("a coroutine closure of this kind");
    around->coroutine = Coroutine::None;
    /* (what it uses of the closure's it borrows from that) */
    e->has_parameters_of = true;
    e->left = around->left;
    /* (its result is the value the coroutine ends with) */
    e->annotation = around->annotation;
    around->annotation = nullptr;
    around->left = e;
    e->ends_temporaries = true;
}

/* async { }, async move |a| { }, gen { } */
Expression *Parser::coroutine_expression()
{
    Expression *e = make(Expression::Kind::Closure, current.at);
    e->coroutine = coroutine_word();
    if (at(TokenKind::Or) || at(TokenKind::OrOr) || at(TokenKind::For) ||
        ((at(TokenKind::Move) || at(TokenKind::Use)) &&
         ahead(1).kind != TokenKind::LeftBrace))
        return coroutine_closure(e);
    const bool had_yield = has_yield;
    e->is_tracked = std::exchange(is_tracked_next, false);
    if (at(TokenKind::Use))
        gate(current.at, "ergonomic_clones",
             "ergonomic clones are experimental");
    e->is_move = take(TokenKind::Move) || take(TokenKind::Use);
    MovedIn moved{.outer = moved_in, .made = {}};
    moved_in = &moved;
    e->left = block_expression();
    e->left->ends_temporaries = true;
    has_yield = had_yield;
    moved_in = moved.outer;
    return behind_moved(e, moved);
}

/* f has the attributes given: #[track_caller] or not */
void Parser::track(Function &f, const Attributes &given)
{
    f.is_tracked = given.is_tracked;
    if (f.is_tracked && f.coroutine != Coroutine::None &&
        !unit.has_feature(*scope->root(), "async_fn_track_caller"))
        unit.lint(Lint::UngatedAsyncTrackCaller, given.tracked_at,
                  "`#[track_caller]` on async functions is a no-op");
}

/* f's result is what its body's coroutine ends with, or gives */
void Parser::returns_coroutine(Function *f, OwnedArray<TypeSyntax *> &found)
{
    std::array<const char *, 2> names{"future", "Future"};
    const char *binding = "Output";
    if (f->coroutine == Coroutine::Gen) {
        names = {"iter", "Iterator"};
        binding = "Item";
    } else if (f->coroutine == Coroutine::AsyncGen) {
        names = {"async_iter", "AsyncIterator"};
        binding = "Item";
    }
    TypeSyntax *result = f->result;
    if (!result) {
        result = unit.pool.make<TypeSyntax>();
        result->kind = TypeSyntax::Kind::Tuple;
        result->at = f->at;
    }
    const TypeBinding is{.name = unit.intern(binding),
                         .at = result->at,
                         .type = result,
                         .is_made = true};
    Path *path =
        library_path(result->at, common::vspan(names.data(), names.size()));
    path->is_made = true;
    path->segments[2].bindings = unit.pool.list(&is, 1);
    auto *t = unit.pool.make<TypeSyntax>();
    t->kind = TypeSyntax::Kind::Opaque;
    t->at = result->at;
    t->function = f;
    t->number = found.size();
    t->bounds = unit.pool.list(&path, 1);
    found.push_back(t);
    f->result = t;
    /* (a trait's function without a body has no use of its patterns) */
    OwnedArray<Pattern *> taken;
    for (uint32_t i = 0; i < f->parameters.count; i++) {
        std::array<char, 24> name{};
        snprintf(name.data(), name.size(), "_argument#%u", i);
        const List<char> kept = unit.pool.list(
            name.data(), static_cast<uint32_t>(strlen(name.data())) + 1);
        Parameter &p = f->parameters[i];
        taken.push_back(p.pattern);
        p.pattern = binding_of(unit.intern(kept.items), p.pattern->at);
    }
    f->taken = unit.pool.list(taken);
}

Pattern *Parser::binding_of(Name name, Location at)
{
    auto *p = unit.pool.make<Pattern>();
    p->kind = Pattern::Kind::Binding;
    p->at = p->name_at = at;
    p->name = name;
    return p;
}

Expression *Parser::path_to(Name name, Location at)
{
    Expression *e = make(Expression::Kind::Path, at);
    e->path = named_type(name, at)->path;
    return e;
}

/* { body } as { async move { let pattern = argument; ...; { body } } }.  Every
   argument lives in it, so one whose pattern may leave it gets a variable of
   its own first */
void Parser::coroutine_body(Block &into, const Function &f)
{
    auto *body = unit.pool.make<Block>();
    *body = into;
    body->refused = nullptr;
    OwnedArray<Statement> statements;
    for (uint32_t i = 0; i < f.taken.count; i++) {
        Pattern *pattern = f.taken[i];
        const Name name = f.parameters[i].pattern->name;
        const Location at = pattern->at;
        Pattern *own = binding_of(name, at);
        own->is_mutable = true;
        if (pattern->kind != Pattern::Kind::Binding || pattern->element ||
            pattern->by_reference)
            statements.push_back({.pattern = own,
                                  .value = path_to(name, at),
                                  .has_semicolon = true,
                                  .at = at});
        statements.push_back({.pattern = pattern,
                              .value = path_to(name, at),
                              .has_semicolon = true,
                              .at = at});
    }
    auto *whole = unit.pool.make<Block>();
    whole->at = into.at;
    whole->scope = into.scope;
    /* (the tail's temporaries go before the parameters) */
    whole->ends_tail = true;
    whole->statements = unit.pool.list(statements);
    whole->tail = make(Expression::Kind::Block, into.at);
    whole->tail->block = body;
    whole->tail->ends_temporaries = true;
    Expression *e = make(Expression::Kind::Closure, into.at);
    e->is_whole_body = true;
    e->coroutine = f.coroutine;
    e->is_move = true;
    e->left = make(Expression::Kind::Block, into.at);
    e->left->block = whole;
    e->left->ends_temporaries = true;
    into.statements = {};
    into.tail = e;
}

/* for await a in b { }, as
   { let mut iterator = into_async_iter(b);
     while let Some(a) = __next(&mut iterator).await { } } */
Expression *Parser::for_await(Expression *loop, const Token &label)
{
    const Location at = loop->at;
    const Name name = unit.intern("iterator#");
    Pattern *element = pattern();
    expect(TokenKind::In);
    Expression *of = expression_before_block();

    Expression *begins = make(Expression::Kind::Call, at);
    begins->left = make(Expression::Kind::Path, at);
    begins->left->path = library_path(
        at, std::to_array<const char *>(
                {"async_iter", "IntoAsyncIterator", "into_async_iter"}));
    begins->items = unit.pool.list(&of, 1);
    Pattern *iterator = binding_of(name, at);
    iterator->is_mutable = true;
    const Statement first{
        .pattern = iterator, .value = begins, .has_semicolon = true, .at = at};

    Expression *borrowed = make(Expression::Kind::Borrow, at);
    borrowed->is_mutable = true;
    borrowed->left = path_to(name, at);
    Expression *next = make(Expression::Kind::Call, at);
    next->left = make(Expression::Kind::Path, at);
    next->left->path =
        library_path(at, std::to_array<const char *>({"__library", "__next"}));
    next->items = unit.pool.list(&borrowed, 1);
    Expression *awaited = make(Expression::Kind::Await, at);
    awaited->left = next;
    auto *some = unit.pool.make<Pattern>();
    some->kind = Pattern::Kind::TupleStruct;
    some->at = at;
    some->path = library_path(
        at, std::to_array<const char *>({"option", "Option", "Some"}));
    const FieldPattern field{.pattern = element};
    some->fields = unit.pool.list(&field, 1);
    loop->kind = Expression::Kind::While;
    loop->left = make(Expression::Kind::Let, at);
    loop->left->pattern = some;
    loop->left->left = awaited;
    loop->name = label.name;
    loop->name_at = label.at;
    loop->block = block();

    auto *whole = unit.pool.make<Block>();
    whole->at = at;
    whole->scope = scope;
    whole->statements = unit.pool.list(&first, 1);
    whole->tail = loop;
    Expression *made = make(Expression::Kind::Block, at);
    made->block = whole;
    return made;
}

} // namespace rust

} // extern "C++"
