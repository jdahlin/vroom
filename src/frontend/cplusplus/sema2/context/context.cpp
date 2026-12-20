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
    return not_yet(at.first_token(), subclause, what);
}

NoneT Context::not_yet(SyntaxElement at, const char *subclause,
                       const char *what)
{
    if (at.is_token())
        return not_yet(at.token(), subclause, what);
    return not_yet(at.first_token(), subclause, what);
}

NoneT Context::not_yet(TokenIndex at, const char *subclause, const char *what)
{
    SourcePosition p = tokens.position(at);
    dprintf(errfd, "%s:%u:%u: error: -fsema2 does not analyse %s yet [%s]\n",
            p.file_name, p.line, p.column, what, subclause);
    error_count++;
    return none_value;
}

NoneT Context::ill_formed(TokenIndex at, const char *rule, const char *message)
{
    SourcePosition p = tokens.position(at);
    dprintf(errfd, "%s:%u:%u: error: %s [%s]\n", p.file_name, p.line, p.column,
            message, rule);
    error_count++;
    return none_value;
}

bool Context::spells(TokenIndex identifier, const char *text)
{
    char storage_text[256];
    common::Buffer spelling;
    buffer_fixed(&spelling, storage_text, sizeof storage_text);
    size_t n = tokens.spelling(identifier, &spelling);
    return !spelling.failed && n == strlen(text) &&
           !memcmp(spelling.p, text, n);
}

LiteralKind Context::literal_kind(TokenIndex literal)
{
    return tokens[literal].literal;
}

Type Context::integer_literal_type(TokenIndex literal)
{
    return Type::fundamental(tokens[literal].type);
}

uint64_t Context::integer_literal_value(TokenIndex literal)
{
    return tokens.files.value_of(tokens[literal]).value;
}

Expression Context::prvalue_literal(TokenIndex at, Type type, uint64_t value)
{
    storage.expressions.append({.type = type,
                                .category = ValueCategory::Prvalue,
                                .at = at,
                                .value = value});
    return Expression(storage, storage.expressions.size() - 1);
}

Statement Context::return_statement(TokenIndex at, Optional<Expression> operand)
{
    Optional<uint32_t> record;
    if (operand)
        record = operand->index();
    storage.statements.append({.kind = StatementKind::Return,
                               .at = at,
                               .operand = record,
                               .first = 0,
                               .count = 0});
    return Statement(storage, storage.statements.size() - 1);
}

Statement Context::compound_statement(TokenIndex at,
                                      const OwnedArray<Statement> &statements)
{
    uint32_t first = storage.statement_lists.size();
    for (uint32_t i = 0; i < statements.size(); i++)
        storage.statement_lists.append(statements[i].index());
    storage.statements.append({.kind = StatementKind::Compound,
                               .at = at,
                               .operand = none_value,
                               .first = first,
                               .count = statements.size()});
    return Statement(storage, storage.statements.size() - 1);
}

Function Context::define_function(TokenIndex name, Type returns, Statement body,
                                  bool main)
{
    storage.functions.append(
        {.return_type = returns, .body = body.index(), .main = main});
    storage.declarations.append({.kind = DeclarationKind::Function,
                                 .name = name,
                                 .definition = true,
                                 .detail = storage.functions.size() - 1});
    return Function(storage, storage.declarations.size() - 1);
}

} // namespace cplusplus::sema2
