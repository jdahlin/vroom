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

    Context &context;
    BackEnd &back_end;
};

} // namespace cplusplus::sema2
