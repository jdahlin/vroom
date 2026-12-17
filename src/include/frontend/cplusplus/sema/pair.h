/*
 * sema/pair.h: the handles of sema/pair-type.h.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_PAIR_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_PAIR_H

namespace cplusplus
{

inline sema::FunctionOrVariable::FunctionOrVariable(Function function)
    : Declared(function)
{
}
inline Optional<sema::Function>
sema::FunctionOrVariable::function(const SemanticAnalysis &analysis) const
{
    return analysis.as_function(id);
}
inline sema::FunctionOrVariable::FunctionOrVariable(Variable variable)
    : Declared(variable)
{
}
inline Optional<sema::Variable>
sema::FunctionOrVariable::variable(const SemanticAnalysis &analysis) const
{
    return analysis.as_variable(id);
}
VCC_HANDLE_OF(FunctionOrVariable, function_or_variable,
              x.kind == Entity::Kind::Function ||
                  (x.kind == Entity::Kind::Variable && !x.nonstatic_member))

inline sema::VariableOrBinding::VariableOrBinding(Variable variable)
    : Declared(variable)
{
}
inline Optional<sema::Variable>
sema::VariableOrBinding::variable(const SemanticAnalysis &analysis) const
{
    return analysis.as_variable(id);
}
inline sema::VariableOrBinding::VariableOrBinding(
    StructuredBinding structured_binding)
    : Declared(structured_binding)
{
}
inline Optional<sema::StructuredBinding>
sema::VariableOrBinding::structured_binding(
    const SemanticAnalysis &analysis) const
{
    return analysis.as_structured_binding(id);
}
VCC_HANDLE_OF(VariableOrBinding, variable_or_binding,
              x.kind == Entity::Kind::StructuredBinding ||
                  (x.kind == Entity::Kind::Variable && !x.nonstatic_member))

inline sema::FieldOrFunction::FieldOrFunction(Field field) : Declared(field)
{
}
inline Optional<sema::Field>
sema::FieldOrFunction::field(const SemanticAnalysis &analysis) const
{
    return analysis.as_field(id);
}
inline sema::FieldOrFunction::FieldOrFunction(Function function)
    : Declared(function)
{
}
inline Optional<sema::Function>
sema::FieldOrFunction::function(const SemanticAnalysis &analysis) const
{
    return analysis.as_function(id);
}
VCC_HANDLE_OF(FieldOrFunction, field_or_function,
              x.kind == Entity::Kind::Function ||
                  (x.kind == Entity::Kind::Variable && x.nonstatic_member))

} // namespace cplusplus

#endif
