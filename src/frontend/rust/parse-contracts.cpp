/*
 * parse-contracts.cpp: what a function requires and ensures
 * (#![feature(contracts)]): #[requires(c)] and #[ensures(|result| c)], or
 * `contract_requires { c }` and `contract_ensures { |result| c }` before its
 * body.  Checked at run time with -Zcontract-checks=yes only.
 */
module;

#include <array>
#include <stddef.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* at the clause's delimiter: past it */
void Parser::contract_clause(bool ensures)
{
    ContractClause &clause = clauses[static_cast<size_t>(ensures)];
    clause.at = here();
    clause.is_there = true;
    skip_tree();
}

/* the clauses before f's body and those of its attributes */
void Parser::written_contract(Contract &out)
{
    while (at_word("contract_requires") || at_word("contract_ensures")) {
        const bool ensures = at_word("contract_ensures");
        advance();
        contract_clause(ensures);
    }
    out = clauses;
    clauses = {};
}

/* { statements; condition }: the statements are around the body too */
Expression *Parser::condition_of(const ContractClause &clause,
                                 OwnedArray<Statement> &statements)
{
    go_back(clause.at);
    const TokenKind closes_with = tokens[closing(position)].kind;
    advance();
    Expression *condition = nullptr;
    while (!at(closes_with) && !at(TokenKind::End))
        statement(statements, condition);
    expect(closes_with);
    if (condition)
        return condition;
    fail("an expression");
    return make(Expression::Kind::Tuple, current.at);
}

Expression *Parser::library_call(Location at,
                                 common::VspanRange<const char *const> names,
                                 List<Expression *> arguments)
{
    Expression *call = make(Expression::Kind::Call, at);
    call->left = make(Expression::Kind::Path, at);
    call->left->path = library_path(at, names);
    call->items = arguments;
    return call;
}

/* { body } as { contract_check_requires(|| c);
                 let ensured = Some(build_check_ensures(c));
                 contract_check_ensures(ensured, { body }) },
   with each `return` in it one from the inner block */
void Parser::contract_body(Block &into, const Contract &contract)
{
    static constexpr auto check_requires =
        std::to_array<const char *>({"intrinsics", "contract_check_requires"});
    static constexpr auto check_ensures =
        std::to_array<const char *>({"intrinsics", "contract_check_ensures"});
    static constexpr auto build =
        std::to_array<const char *>({"contracts", "build_check_ensures"});
    static constexpr auto some =
        std::to_array<const char *>({"option", "Option", "Some"});
    const Location at = into.at;
    auto *body = unit.pool.make<Block>();
    *body = into;
    body->refused = nullptr;
    Module *const outside = scope;
    scope = unit.pool.make<Module>();
    *scope = {.at = at,
              .parent = outside,
              .in_core = outside->in_core,
              .edition = outside->edition,
              .is_block = true};
    body->scope->parent = scope;
    OwnedArray<Statement> statements;
    const auto &[requires_it, ensures_it] = contract;
    if (requires_it.is_there) {
        Expression *closure = make(Expression::Kind::Closure, at);
        closure->left = condition_of(requires_it, statements);
        closure->left->ends_temporaries = true;
        statements.push_back(
            {.value =
                 library_call(at, check_requires, unit.pool.list(&closure, 1)),
             .has_semicolon = true,
             .at = at});
    }
    Expression *whole = make(Expression::Kind::Block, at);
    whole->block = body;
    if (ensures_it.is_there) {
        Expression *condition = condition_of(ensures_it, statements);
        Expression *built =
            library_call(at, build, unit.pool.list(&condition, 1));
        const Name name = unit.intern("ensured#");
        statements.push_back(
            {.pattern = binding_of(name, at),
             .value = library_call(at, some, unit.pool.list(&built, 1)),
             .has_semicolon = true,
             .at = at});
        Expression *leaves = make(Expression::Kind::Break, at);
        leaves->left = whole;
        /* (a break without a label is one of this kind of block's) */
        leaves->is_try_block = true;
        Expression *made = make(Expression::Kind::Loop, at);
        made->is_labeled_block = made->is_try_block = true;
        made->takes_returns = true;
        made->block = unit.pool.make<Block>();
        made->block->at = at;
        made->block->scope = body->scope;
        made->block->tail = leaves;
        const std::array<Expression *, 2> arguments = {path_to(name, at), made};
        whole = library_call(at, check_ensures,
                             unit.pool.list(arguments.data(), 2));
    }
    into.scope = scope;
    into.statements = unit.pool.list(statements);
    into.tail = whole;
    scope = outside;
}

} // namespace rust

} // extern "C++"
