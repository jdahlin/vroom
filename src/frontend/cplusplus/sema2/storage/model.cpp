/*
 * model.cpp: the model's handles, read from storage.
 */
#include "storage.h"
#include "../model/scope.h"

namespace cplusplus::sema2
{

Type Expression::type() const
{
    return home->expressions[slot].type;
}

ValueCategory Expression::category() const
{
    return home->expressions[slot].category;
}

Location Expression::where() const
{
    return home->expressions[slot].where;
}

StatementKind Statement::kind() const
{
    return home->statements[slot].kind;
}

Location Statement::where() const
{
    return home->statements[slot].where;
}

Optional<Expression> Statement::operand() const
{
    Optional<uint32_t> operand = home->statements[slot].operand;
    if (!operand)
        return none_value;
    return Expression(*home, *operand);
}

uint32_t Statement::statement_count() const
{
    return home->statements[slot].count;
}

Statement Statement::statement(uint32_t i) const
{
    const Storage::StatementRecord &s = home->statements[slot];
    check_element(i < s.count);
    return Statement(*home, home->statement_lists[s.first + i]);
}

DeclarationKind Declaration::kind() const
{
    return home->declarations[slot].kind;
}

Name Declaration::name() const
{
    return home->declarations[slot].name;
}

Location Declaration::where() const
{
    return home->declarations[slot].where;
}

bool Declaration::is_defined() const
{
    return home->declarations[slot].defined;
}

Optional<Function> Declaration::as_function() const
{
    if (kind() != DeclarationKind::Function)
        return none_value;
    return Function(*home, slot);
}

Optional<Variable> Declaration::as_variable() const
{
    if (kind() != DeclarationKind::Variable)
        return none_value;
    return Variable(*home, slot);
}

/* an entity's own record */
static const Storage::FunctionRecord &function_record(const Storage &storage,
                                                      uint32_t declaration)
{
    return storage.functions[storage.declarations[declaration].detail];
}

static const Storage::VariableRecord &variable_record(const Storage &storage,
                                                      uint32_t declaration)
{
    return storage.variables[storage.declarations[declaration].detail];
}

Type Function::return_type() const
{
    return function_record(*home, slot).return_type;
}

Optional<Statement> Function::body() const
{
    Optional<uint32_t> body = function_record(*home, slot).body;
    if (!body)
        return none_value;
    return Statement(*home, *body);
}

bool Function::is_main() const
{
    return function_record(*home, slot).main;
}

Type Variable::type() const
{
    return variable_record(*home, slot).type;
}

Optional<Expression> Variable::initializer() const
{
    Optional<uint32_t> initializer = variable_record(*home, slot).initializer;
    if (!initializer)
        return none_value;
    return Expression(*home, *initializer);
}

Optional<Declaration> Scope::find(Name name) const
{
    for (uint32_t i = 0; i < declarations.size(); i++) {
        Declaration d(storage, declarations[i]);
        if (d.name() == name)
            return d;
    }
    return none_value;
}

Declaration Scope::operator[](uint32_t i) const
{
    return Declaration(storage, declarations[i]);
}

uint64_t Expression::value() const
{
    return home->expressions[slot].value;
}

void Scope::declare(Declaration declared)
{
    declarations.append(declared.index());
}

} // namespace cplusplus::sema2
