/*
 * statistics.cpp: -fcxx-sema2-statistics (doc/PLAN-sema2.md, "Measurements"):
 * what the model's handles and storage's records cost, and how many records
 * a translation unit made.  `vtest sema2-model` reads it.
 *
 * Two kinds of fact.  Invariants are static_asserts below: a handle and a
 * record are trivially copyable (records move with realloc, handles are
 * passed by value), an optional index is its index's four bytes.  Sizes are
 * observations: printed, compared across commits by hand, never a test's
 * threshold, since a new rule may rightly grow a record.
 */
#include <stdio.h>
#include <type_traits>

#include "../context/context.h"

namespace cplusplus::sema2
{

namespace
{

template <typename T>
constexpr bool plain =
    std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>;

/* the handles: by value everywhere */
static_assert(plain<Declaration> && plain<Function> && plain<Variable> &&
              plain<Class> && plain<DataMember> && plain<Namespace> &&
              plain<Template> && plain<Scope> && plain<Expression> &&
              plain<Statement> && plain<Type> && plain<Name> &&
              plain<Location>);
/* an index or none in four bytes (index.h) */
static_assert(sizeof(DeclarationIndex) == 4 &&
              sizeof(Optional<DeclarationIndex>) == 4 &&
              sizeof(Optional<ExpressionIndex>) == 4 &&
              sizeof(Optional<StatementIndex>) == 4 &&
              sizeof(Optional<ScopeIndex>) == 4);

template <typename T> void representation(int fd, const char *name)
{
    dprintf(fd, "sema2-statistics: representation\t%s\t%zu\t%zu\n", name,
            sizeof(T), alignof(T));
}

template <typename I, typename R>
void table(int fd, const char *name, const Table<I, R> &t)
{
    dprintf(fd, "sema2-statistics: table\t%s\t%u\t%u\t%zu\t%u\n", name,
            t.size(), t.room(), sizeof(R), t.grown());
}

} // namespace

void Context::print_statistics(int fd) const
{
    representation<Declaration>(fd, "Declaration");
    representation<Function>(fd, "Function");
    representation<Variable>(fd, "Variable");
    representation<Scope>(fd, "Scope");
    representation<Expression>(fd, "Expression");
    representation<Statement>(fd, "Statement");
    representation<Type>(fd, "Type");
    representation<Name>(fd, "Name");
    representation<Location>(fd, "Location");
    representation<Optional<Declaration>>(fd, "Optional<Declaration>");
    representation<Optional<Type>>(fd, "Optional<Type>");
    representation<Optional<DeclarationIndex>>(fd,
                                               "Optional<DeclarationIndex>");
    representation<Run<ExpressionIndex>>(fd, "Run<ExpressionIndex>");
    representation<DeclarationDetail>(fd, "DeclarationDetail");
    representation<Parameter>(fd, "Parameter");
    representation<FunctionParameters>(fd, "FunctionParameters");
    representation<TemplateParameter>(fd, "TemplateParameter");
    representation<Storage::ExpressionRecord>(fd, "ExpressionRecord");
    representation<Storage::StatementRecord>(fd, "StatementRecord");
    representation<Storage::DeclarationRecord>(fd, "DeclarationRecord");
    representation<Storage::ScopeRecord>(fd, "ScopeRecord");
    representation<Storage::NamespaceRecord>(fd, "NamespaceRecord");
    representation<Storage::ClassRecord>(fd, "ClassRecord");
    representation<Storage::TemplateRecord>(fd, "TemplateRecord");
    representation<Storage::FunctionRecord>(fd, "FunctionRecord");
    representation<Storage::VariableRecord>(fd, "VariableRecord");
    representation<Context>(fd, "Context");
    table(fd, "expressions", storage.expressions);
    table(fd, "statements", storage.statements);
    table(fd, "statement_lists", storage.statement_lists);
    table(fd, "variable_lists", storage.variable_lists);
    table(fd, "expression_lists", storage.expression_lists);
    table(fd, "declarations", storage.declarations);
    table(fd, "functions", storage.functions);
    table(fd, "parameters", storage.parameters);
    table(fd, "variables", storage.variables);
    table(fd, "scopes", storage.scopes);
    table(fd, "namespaces", storage.namespaces);
    table(fd, "templates", storage.templates);
    table(fd, "classes", storage.classes);
    table(fd, "template_parameters", storage.template_parameters);
}

} // namespace cplusplus::sema2
