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
    codegen::gen::Value local_slot(Variable v,
                                   codegen::gen::FunctionBuilder &b);
    Optional<int64_t> constant(Expression e);
    void refuse(Location at, const char *subclause, const char *what);

    Context &context;
    BackEnd &back_end;
    /* by declaration index: a global variable's symbol, a local variable's
       slot in the function being lowered */
    OwnedArray<Optional<uint32_t>> globals;
    OwnedArray<Optional<codegen::gen::Value>> locals;
    /* a refusal in the function being lowered */
    bool failed = false;
};

} // namespace cplusplus::sema2
