/*
 * lowering.h: sema2's model to the code generator (doc/PLAN-sema2.md,
 * "Lowering"): each entity a symbol of the back end, each function body
 * VIR built through codegen/gen.h.  Failed folds are cached on the model.
 */
#pragma once

#include "../context/context.h"
#include "back-end.h"

namespace cplusplus::sema2
{

class Lowering
{
  public:
    /* how a value of `type` is held: none for one not lowered yet */
    Optional<codegen::gen::Scalar> scalar_of(Type type) const;
    Lowering(Context &context, BackEnd &back_end, bool statistics)
        : context(context), back_end(back_end), statistics(statistics)
    {
    }
    uint64_t constant_visits() const
    {
        return constant_visit_count;
    }
    /* every entity of the translation unit's namespaces, in declaration
       order */
    void translation_unit();

  private:
    void scope(Scope region, bool functions);
    void function(Function f);
    void variable(Variable v);
    void statement(Statement s, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value expression(Expression e,
                                   codegen::gen::FunctionBuilder &b);
    void parameter_slots(Function f, codegen::gen::FunctionBuilder &b);
    void local_variable(Variable v, codegen::gen::FunctionBuilder &b);
    void local_array(Variable v, ArrayType array,
                     codegen::gen::FunctionBuilder &b);
    codegen::gen::Value local_slot(Variable v, codegen::gen::Scalar scalar,
                                   codegen::gen::FunctionBuilder &b);
    codegen::gen::Value address(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value variable_address(Variable v, Location at,
                                         codegen::gen::FunctionBuilder &b);
    codegen::gen::Value initial_value(Type type, Expression initializer,
                                      codegen::gen::FunctionBuilder &b);
    Optional<int64_t> constant(Expression e);
    Optional<int64_t> constant_impl(Expression e);
    codegen::gen::Value binary(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value unary(Expression e, codegen::gen::FunctionBuilder &b);
    codegen::gen::Value assign(Expression e, codegen::gen::FunctionBuilder &b);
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
    /* [expr.ass]/1, /6: the RHS and its already emitted value always
       travel together. Only a compound assignment reads the old LHS. */
    struct AssignmentState {
        Expression operand;
        codegen::gen::Value right;
        Optional<codegen::gen::Value> old_left;
    };
    Optional<AssignmentState> assignment;
    bool evaluating_initializer = false;
    bool statistics;
    uint64_t constant_visit_count = 0;
    /* [ext:clang_vla] the stack as it was before the innermost block's
       first variable length array, given back where the block ends */
    Optional<codegen::gen::Value> block_stack;
    /* the function being lowered, and the names of its static locals so
       far ([abi:mangling-scope]'s discriminators) */
    Optional<Function> lowered;
    OwnedArray<Name> static_locals;
    /* a refusal in the function being lowered */
    bool failed = false;
};

} // namespace cplusplus::sema2
