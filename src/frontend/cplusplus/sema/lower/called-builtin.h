/*
 * called-builtin.h: a call of a processor's builtin as the code generator's
 * library asks for it (codegen/builtin-call.h).
 */
#pragma once

#include "lowering.h"

namespace cplusplus::sema
{

class CalledBuiltin final : public codegen::gen::BuiltinCall
{
  public:
    using Value = codegen::gen::Value;

    CalledBuiltin(Lowering &lowering, codegen::gen::FunctionBuilder &b,
                  Expression call, Optional<Value> into);
    Shape shape(uint32_t i) const override;
    Shape result() const override;
    std::optional<int64_t> constant(uint32_t i) override;
    Value value(uint32_t i) override;
    void discard(uint32_t i) override;
    /* `into`, or a temporary */
    Value destination() override;

  private:
    Expression argument(uint32_t i) const;
    Shape shape_of(Type type) const;

    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
    Expression e;
    Optional<Value> into;
};

} // namespace cplusplus::sema
