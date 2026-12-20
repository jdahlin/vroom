/*
 * model.cpp: the model's handles, read from storage.
 */
#include "storage.h"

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

TokenIndex Expression::at() const
{
    return home->expressions[slot].at;
}

StatementKind Statement::kind() const
{
    return home->statements[slot].kind;
}

TokenIndex Statement::at() const
{
    return home->statements[slot].at;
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

TokenIndex Declaration::name() const
{
    return home->declarations[slot].name;
}

bool Declaration::is_definition() const
{
    return home->declarations[slot].definition;
}

/* a function's own record */
static const Storage::FunctionRecord &function_record(const Storage &storage,
                                                      uint32_t declaration)
{
    return storage.functions[storage.declarations[declaration].detail];
}

Type Function::return_type() const
{
    return function_record(*home, slot).return_type;
}

Statement Function::body() const
{
    return Statement(*home, function_record(*home, slot).body);
}

bool Function::is_main() const
{
    return function_record(*home, slot).main;
}

} // namespace cplusplus::sema2
