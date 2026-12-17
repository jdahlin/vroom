/*
 * sema/pair-type.h: handles of an entity that is one of two kinds, for the
 * functions asked about either.  The entity says which.  Included by sema.h
 * above semantic_analysis; inline definitions in sema/pair.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_PAIR_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_PAIR_TYPE_H

namespace cplusplus::sema
{

class Function;
class Variable;
class StructuredBinding;
class Field;

class FunctionOrVariable : public Declared
{
  public:
    FunctionOrVariable() = default;
    FunctionOrVariable(Function function);
    FunctionOrVariable(Variable variable);
    Optional<Function> function(const SemanticAnalysis &analysis) const;
    Optional<Variable> variable(const SemanticAnalysis &analysis) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

class VariableOrBinding : public Declared
{
  public:
    VariableOrBinding() = default;
    VariableOrBinding(Variable variable);
    VariableOrBinding(StructuredBinding structured_binding);
    Optional<Variable> variable(const SemanticAnalysis &analysis) const;
    Optional<StructuredBinding>
    structured_binding(const SemanticAnalysis &analysis) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

class FieldOrFunction : public Declared
{
  public:
    FieldOrFunction() = default;
    FieldOrFunction(Field field);
    FieldOrFunction(Function function);
    Optional<Field> field(const SemanticAnalysis &analysis) const;
    Optional<Function> function(const SemanticAnalysis &analysis) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

} // namespace cplusplus::sema

#endif
