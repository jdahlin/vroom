/*
 * context.cpp: sema2's context: diagnostics as clang prints an error, the
 * lexer's answers, the model's records.
 */
#include "context.h"

#include <array>
#include <stdio.h>
#include <string.h>

#include "common/buffer.h"

namespace cplusplus::sema2
{

Failed Context::not_yet(SyntaxRef at, const char *subclause, const char *what)
{
    return not_yet(Location(at.first_token()), subclause, what);
}

Failed Context::not_yet(SyntaxElement at, const char *subclause,
                        const char *what)
{
    return not_yet(location(at), subclause, what);
}

Failed Context::not_yet(Location at, const char *subclause, const char *what)
{
    SourcePosition p = tokens.position(at.token);
    dprintf(errfd, "%s:%u:%u: error: -fsema2 does not analyse %s yet [%s]\n",
            p.file_name, p.line, p.column, what, subclause);
    error_count++;
    return {Failure::Unsupported};
}

Failed Context::ill_formed(SyntaxElement at, const char *rule,
                           const char *message)
{
    return ill_formed(location(at), rule, message);
}

Failed Context::ill_formed(Location at, const char *rule, const char *message)
{
    SourcePosition p = tokens.position(at.token);
    dprintf(errfd, "%s:%u:%u: error: %s [%s]\n", p.file_name, p.line, p.column,
            message, rule);
    error_count++;
    return {Failure::Diagnosed};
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

Location Context::location_after(SyntaxRef written)
{
    return Location(written.end_token());
}

Name Context::name(SyntaxElement identifier)
{
    return Name(tokens.identifier(identifier.token()));
}

bool Context::spells(SyntaxElement identifier, const char *text)
{
    std::array<char, 256> storage_text{};
    common::Buffer spelling{};
    buffer_fixed(&spelling, storage_text.data(), storage_text.size());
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
    return Expression(
        storage,
        storage.expressions.append(
            {.type = type.stored(),
             .category = ValueCategory::Prvalue,
             .kind = ExpressionKind::Literal,
             .where = at,
             .payload = {
                 .literal = {.low = static_cast<uint32_t>(value),
                             .high = static_cast<uint32_t>(value >> 32)}}}));
}

Expression Context::name_expression(Location at, Variable variable)
{
    return Expression(
        storage, storage.expressions.append(
                     {.type = variable.type().stored(),
                      .category = ValueCategory::Lvalue,
                      .kind = ExpressionKind::Name,
                      .where = at,
                      .payload = {.name = {.declaration = variable.index()}}}));
}

Expression Context::lvalue_to_rvalue(Expression glvalue)
{
    return Expression(
        storage,
        storage.expressions.append(
            {.type = glvalue.type().stored(),
             .category = ValueCategory::Prvalue,
             .kind = ExpressionKind::LvalueToRvalue,
             .where = glvalue.where(),
             .payload = {.lvalue_to_rvalue = {.glvalue = glvalue.index()}}}));
}

/* a run of a list: the elements' indexes, appended together */
template <typename Element, typename H>
static Run<Element> list(List<Element> &elements, const OwnedArray<H> &handles)
{
    Run<Element> run{.first = elements.next(), .count = handles.size()};
    for (H handle : handles)
        elements.append(handle.index());
    return run;
}

Expression Context::call(Location at, Function function,
                         const OwnedArray<Expression> &arguments)
{
    /* [expr.call]/14: "A function call is an lvalue if the result type is
       an lvalue reference type or an rvalue reference to function type,
       an xvalue if the result type is an rvalue reference to object type,
       and a prvalue otherwise" (no reference types yet) */
    Run<ExpressionIndex> run = list(storage.expression_lists, arguments);
    return Expression(storage,
                      storage.expressions.append(
                          {.type = function.return_type().stored(),
                           .category = ValueCategory::Prvalue,
                           .kind = ExpressionKind::Call,
                           .where = at,
                           .payload = {.call = {.function = function.index(),
                                                .arguments = run}}}));
}

/* an operand's index, or none */
static Optional<ExpressionIndex> index_of(Optional<Expression> e)
{
    if (!e)
        return none_value;
    return e->index();
}

Statement Context::expression_statement(Location at,
                                        Optional<Expression> operand)
{
    return Statement(storage, storage.statements.append(
                                  {.kind = StatementKind::Expression,
                                   .where = at,
                                   .payload = {.operand = index_of(operand)}}));
}

void Context::initialize_variable(Variable variable, Expression initializer)
{
    Storage::DeclarationRecord &d = storage.declarations[variable.index()];
    storage.variables[d.detail.variable_record()].initializer =
        initializer.index();
}

Statement Context::return_statement(Location at, Optional<Expression> operand)
{
    return Statement(storage, storage.statements.append(
                                  {.kind = StatementKind::Return,
                                   .where = at,
                                   .payload = {.operand = index_of(operand)}}));
}

Statement Context::compound_statement(Location at,
                                      const OwnedArray<Statement> &statements)
{
    Run<StatementIndex> run = list(storage.statement_lists, statements);
    return Statement(
        storage, storage.statements.append({.kind = StatementKind::Compound,
                                            .where = at,
                                            .payload = {.statements = run}}));
}

Statement Context::declaration_statement(Location at,
                                         const OwnedArray<Variable> &declared)
{
    Run<DeclarationIndex> run = list(storage.variable_lists, declared);
    return Statement(
        storage, storage.statements.append({.kind = StatementKind::Declaration,
                                            .where = at,
                                            .payload = {.variables = run}}));
}

void Context::enter_function(Type returns, ParameterList parameters)
{
    return_type = returns;
    current = Scope(storage, region(none_value, ScopeKind::FunctionParameters));
    /* [basic.scope.param]/1: each named parameter is a variable of the
       function parameter scope */
    for (Parameter parameter : parameters)
        if (parameter.name)
            declare_variable(parameter.where, *parameter.name, parameter.type,
                             {.duration = StorageDuration::Automatic,
                              .constexpr_ = false,
                              .internal = false,
                              .defined = true});
}

DeclarationIndex Context::next_declaration() const
{
    return storage.declarations.next();
}

void Context::enter_block()
{
    current = Scope(storage, region(none_value, ScopeKind::Block));
}

Context::Context(TokenStream &tokens, int errfd)
    : tokens(tokens), errfd(errfd),
      current(storage, region(none_value, ScopeKind::Namespace)),
      global(current)
{
}

ScopeIndex Context::region(Optional<DeclarationIndex> owner, ScopeKind kind)
{
    /* (the first region is the global namespace's, in none) */
    Optional<ScopeIndex> enclosing;
    if (storage.scopes.size())
        enclosing = current.index();
    return storage.scopes.append({.owner = owner,
                                  .enclosing = enclosing,
                                  .kind = kind,
                                  .first = none_value,
                                  .last = none_value});
}

DeclarationIndex Context::declare(Name name, Location at, Declared declared)
{
    DeclarationIndex made =
        storage.declarations.append({.name = name,
                                     .where = at,
                                     .defined = declared.defined,
                                     .internal = declared.internal,
                                     .detail = declared.detail,
                                     .scope = current.index(),
                                     .next = none_value,
                                     .same_name = none_value});
    /* (its name's chain in the scope: an overload set, or a declaration
       a later one hides) */
    if (auto same = storage.names.first(current.index(), name)) {
        DeclarationIndex tail = *same;
        while (auto after = storage.declarations[tail].same_name)
            tail = *after;
        storage.declarations[tail].same_name = made;
    } else
        storage.names.add(current.index(), name, made);
    Storage::ScopeRecord &here = storage.scopes[current.index()];
    if (here.last)
        storage.declarations[*here.last].next = made;
    else
        here.first = made;
    here.last = made;
    return made;
}

FunctionParameters Context::parameters_start() const
{
    return {.first = storage.parameters.next(), .count = 0, .variadic = false};
}

void Context::add_parameter(FunctionParameters &list, Parameter parameter)
{
    storage.parameters.append({.type = parameter.type.stored(),
                               .where = parameter.where,
                               .name = parameter.name});
    list.count++;
}

void Context::drop_parameters(FunctionParameters list)
{
    if (list.first.after(list.count) == storage.parameters.next())
        storage.parameters.truncate(list.first);
}

Function Context::declare_function(Location at, Name name, Type returns,
                                   FunctionParameters parameters, bool main,
                                   ConstexprKind constexpr_kind, bool internal)
{
    FunctionRecordIndex record =
        storage.functions.append({.return_type = returns.stored(),
                                  .parameters = parameters,
                                  .definition_parameters = parameters,
                                  .parameter_scope = none_value,
                                  .constexpr_kind = constexpr_kind,
                                  .body = none_value,
                                  .main = main});
    return Function(storage,
                    declare(name, at,
                            {.detail = DeclarationDetail::function(record),
                             .defined = false,
                             .internal = internal}));
}

void Context::define_function(Function function, Statement body,
                              FunctionParameters parameters,
                              Scope parameter_scope)
{
    Storage::DeclarationRecord &d = storage.declarations[function.index()];
    d.defined = true;
    Storage::FunctionRecord &f = storage.functions[d.detail.function_record()];
    f.body = body.index();
    f.definition_parameters = parameters;
    f.parameter_scope = parameter_scope.index();
}

Variable Context::declare_variable(Location at, Name name, Type type,
                                   VariableSpecifics specifics)
{
    VariableRecordIndex record =
        storage.variables.append({.type = type.stored(),
                                  .initializer = none_value,
                                  .constexpr_ = specifics.constexpr_,
                                  .duration = specifics.duration});
    return Variable(storage,
                    declare(name, at,
                            {.detail = DeclarationDetail::variable(record),
                             .defined = specifics.defined,
                             .internal = specifics.internal}));
}

void Context::define_variable(Variable variable)
{
    storage.declarations[variable.index()].defined = true;
}

Template
Context::declare_template(Location at, Name name, DeclarationKind templated,
                          const OwnedArray<TemplateParameter> &parameters)
{
    TemplateParameterIndex first = storage.template_parameters.next();
    for (const TemplateParameter &parameter : parameters)
        storage.template_parameters.append(parameter);
    TemplateRecordIndex record = storage.templates.append(
        {.templated = templated, .first = first, .count = parameters.size()});
    Scope parameters_region = current;
    current = *current.enclosing();
    DeclarationIndex declared =
        declare(name, at,
                {.detail = DeclarationDetail::template_(record),
                 .defined = false,
                 .internal = false});
    current = parameters_region;
    return {storage, declared};
}

Scope Context::template_parameter_scope(
    const OwnedArray<TemplateParameter> &parameters)
{
    Scope region(storage,
                 this->region(none_value, ScopeKind::TemplateParameters));
    Scope saved = current;
    current = region;
    for (const TemplateParameter &parameter : parameters)
        if (parameter.name)
            declare(*parameter.name, parameter.where,
                    {.detail =
                         DeclarationDetail::template_parameter(parameter.kind),
                     .defined = true,
                     .internal = false});
    current = saved;
    return region;
}

void Context::redeclare_template(
    Template declared, const OwnedArray<TemplateParameter> &parameters,
    bool definition)
{
    Storage::DeclarationRecord &d = storage.declarations[declared.index()];
    const Storage::TemplateRecord &t =
        storage.templates[d.detail.template_record()];
    check_element(parameters.size() == t.count);
    /* (the two lists in step) */
    for (uint32_t i = 0; i < t.count; i++)
        if (parameters[i].default_argument)
            storage.template_parameters[t.first.after(i)].default_argument =
                parameters[i].default_argument;
    if (definition)
        d.defined = true;
}

Class Context::declare_class(Location at, Name name, ClassKey key)
{
    /* (its region's owner is the class: the record follows) */
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::class_type(storage.classes.next()),
         .defined = false,
         .internal = false});
    storage.classes.append(
        {.members = region(declared, ScopeKind::Class), .key = key});
    return {storage, declared};
}

DataMember Context::declare_data_member(Location at, Name name, Type type)
{
    VariableRecordIndex record = storage.variables.append(
        {.type = type.stored(), .initializer = none_value});
    return DataMember(storage,
                      declare(name, at,
                              {.detail = DeclarationDetail::data_member(record),
                               .defined = true,
                               .internal = false}));
}

void Context::declare_type_alias(Location at, Name name, Type type)
{
    VariableRecordIndex record = storage.variables.append(
        {.type = type.stored(), .initializer = none_value});
    declare(name, at,
            {.detail = DeclarationDetail::type_alias(record),
             .defined = true,
             .internal = false});
}

void Context::define_class(Class defined)
{
    storage.declarations[defined.index()].defined = true;
}

LookupResult Context::unqualified_lookup(Name name) const
{
    for (Optional<Scope> region = current; region; region = region->enclosing())
        if (auto found = region->find(name))
            return LookupResult(found);
    return LookupResult(none_value);
}

Namespace Context::declare_namespace(Location at, Name name, bool inline_)
{
    /* (its region's owner is the namespace: the record follows) */
    DeclarationIndex declared = declare(
        name, at,
        {.detail = DeclarationDetail::namespace_(storage.namespaces.next()),
         .defined = true,
         .internal = false});
    storage.namespaces.append(
        {.members = region(declared, ScopeKind::Namespace),
         .inline_ = inline_});
    return {storage, declared};
}

} // namespace cplusplus::sema2
