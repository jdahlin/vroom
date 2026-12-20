/*
 * lowering.h: sema2's model to the code generator (doc/PLAN-sema2.md,
 * "Lowering"): each entity a symbol of the back end, each function body
 * VIR built through codegen/gen.h.  It reads the model only.
 */
#pragma once

#include "../context/context.h"
#include "back-end.h"

namespace cplusplus::sema2
{

class Lowering
{
  public:
    Lowering(Context &context, BackEnd &back_end)
        : context(context), back_end(back_end)
    {
    }
    /* every entity of the translation unit's namespaces, in declaration
       order */
    void translation_unit();

  private:
    void scope(Scope region);
    void function(Function f);
    void variable(Variable v);
    void statement(Statement s, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value expression(Expression e,
                                   codegen::gen::FunctionBuilder &b);
    void parameter_slots(Function f, codegen::gen::FunctionBuilder &b);
    void local_variable(Variable v, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value local_slot(Variable v, codegen::gen::Scalar scalar,
                                   codegen::gen::FunctionBuilder &b);
    codegen::gen::Value address(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value variable_address(Variable v, Location at,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value initial_value(Type type, Expression initializer,
                                      codegen::gen::FunctionBuilder &b);
    Optional<int64_t> constant(Expression e);
    codegen::gen::Value binary(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value unary(Expression e, codegen::gen::FunctionBuilder &b);
    Optional<codegen::gen::Scalar> scalar_of(Type type) const;
    codegen::gen::Value arithmetic_conversion(Expression e,
                                              codegen::gen::FunctionBuilder &b);
    void discarded(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value call(Expression e, codegen::gen::FunctionBuilder &b);
    Symbol function_symbol(Function f);
    Optional<Symbol> variable_symbol(Variable v);
    void static_local(Variable v);
    void refuse(Location at, const char *subclause, const char *what);

    Context &context;
    BackEnd &back_end;
    /* by declaration index: a function's or global variable's symbol, a
       local variable's slot in the function being lowered */
    Table<DeclarationIndex, Optional<Symbol>> symbols;
    Table<DeclarationIndex, Optional<codegen::gen::Value>> locals;
    /* the function being lowered, and the names of its static locals so
       far ([abi:mangling-scope]'s discriminators) */
    Optional<Function> lowered;
    OwnedArray<Name> static_locals;
    /* a refusal in the function being lowered */
    bool failed = false;
};

} // namespace cplusplus::sema2
