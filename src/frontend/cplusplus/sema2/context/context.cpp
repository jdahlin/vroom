/*
 * context.cpp: sema2's context: diagnostics as clang prints an error, the
 * lexer's answers, the model's records.
 */
#include "context.h"

#include <stdio.h>
#include <string.h>

#include "common/buffer.h"

namespace cplusplus::sema2
{

NoneT Context::not_yet(SyntaxRef at, const char *subclause, const char *what)
{
    return not_yet(Location(at.first_token()), subclause, what);
}

NoneT Context::not_yet(SyntaxElement at, const char *subclause,
                       const char *what)
{
    return not_yet(location(at), subclause, what);
}

NoneT Context::not_yet(Location at, const char *subclause, const char *what)
{
    SourcePosition p = tokens.position(at.token);
    dprintf(errfd, "%s:%u:%u: error: -fsema2 does not analyse %s yet [%s]\n",
            p.file_name, p.line, p.column, what, subclause);
    error_count++;
    return none_value;
}

NoneT Context::ill_formed(SyntaxElement at, const char *rule,
                          const char *message)
{
    return ill_formed(location(at), rule, message);
}

NoneT Context::ill_formed(Location at, const char *rule, const char *message)
{
    SourcePosition p = tokens.position(at.token);
    dprintf(errfd, "%s:%u:%u: error: %s [%s]\n", p.file_name, p.line, p.column,
            message, rule);
    error_count++;
    return none_value;
}

const char *Context::spelling(Name name, size_t *length) const
{
    /* (the table's number is one less than the token's, 0 being none) */
    return tokens.files.identifiers.spelling(name.identifier - 1, length);
}

Location Context::location(SyntaxElement written)
{
    if (written.is_token())
        return Location(written.token());
    return Location(written.first_token());
}

Name Context::name(SyntaxElement identifier)
{
    return Name(tokens.identifier(identifier.token()));
}

bool Context::spells(SyntaxElement identifier, const char *text)
{
    char storage_text[256];
    common::Buffer spelling;
    buffer_fixed(&spelling, storage_text, sizeof storage_text);
    size_t n = tokens.spelling(identifier.token(), &spelling);
    return !spelling.failed && n == strlen(text) &&
           !memcmp(spelling.p, text, n);
}

LiteralKind Context::literal_kind(SyntaxElement literal)
{
    return tokens[literal.token()].literal;
}

Type Context::integer_literal_type(SyntaxElement literal)
{
    return Type::fundamental(tokens[literal.token()].type);
}

uint64_t Context::integer_literal_value(SyntaxElement literal)
{
    return tokens.files.value_of(tokens[literal.token()]).value;
}

Expression Context::prvalue_literal(Location at, Type type, uint64_t value)
{
    storage.expressions.append({.type = type,
                                .category = ValueCategory::Prvalue,
                                .where = at,
                                .value = value});
    return Expression(storage, storage.expressions.size() - 1);
}

Statement Context::return_statement(Location at, Optional<Expression> operand)
{
    Optional<uint32_t> record;
    if (operand)
        record = operand->index();
    storage.statements.append({.kind = StatementKind::Return,
                               .where = at,
                               .operand = record,
                               .first = 0,
                               .count = 0});
    return Statement(storage, storage.statements.size() - 1);
}

Statement Context::compound_statement(Location at,
                                      const OwnedArray<Statement> &statements)
{
    uint32_t first = storage.statement_lists.size();
    for (uint32_t i = 0; i < statements.size(); i++)
        storage.statement_lists.append(statements[i].index());
    storage.statements.append({.kind = StatementKind::Compound,
                               .where = at,
                               .operand = none_value,
                               .first = first,
                               .count = statements.size()});
    return Statement(storage, storage.statements.size() - 1);
}

Function Context::declare_function(Location at, Name name, Type returns,
                                   bool main)
{
    storage.functions.append(
        {.return_type = returns, .body = none_value, .main = main});
    storage.declarations.append({.kind = DeclarationKind::Function,
                                 .name = name,
                                 .where = at,
                                 .defined = false,
                                 .detail = storage.functions.size() - 1});
    Function declared(storage, storage.declarations.size() - 1);
    global.declare(declared);
    return declared;
}

void Context::define_function(Function function, Statement body)
{
    Storage::DeclarationRecord &d = storage.declarations[function.index()];
    d.defined = true;
    storage.functions[d.detail].body = body.index();
}

Variable Context::define_variable(Location at, Name name, Type type,
                                  Optional<Expression> initializer)
{
    Optional<uint32_t> value;
    if (initializer)
        value = initializer->index();
    storage.variables.append({.type = type, .initializer = value});
    storage.declarations.append({.kind = DeclarationKind::Variable,
                                 .name = name,
                                 .where = at,
                                 .defined = true,
                                 .detail = storage.variables.size() - 1});
    Variable declared(storage, storage.declarations.size() - 1);
    global.declare(declared);
    return declared;
}

} // namespace cplusplus::sema2
