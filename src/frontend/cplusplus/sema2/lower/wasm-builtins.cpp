/*
 * wasm-builtins.cpp: wasm-builtins.h.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

WasmBuiltins::Value WasmBuiltins::call(Expression e, Optional<Value> into)
{
    const frontend::WasmBuiltin &row = *frontend::wasm_builtin_named(
        e.called().builtin_descriptor()->spelling);
    std::array<Value, 3> values = {};
    std::array<uint8_t, 16> bytes = {};
    uint32_t operands = 0;
    uint32_t choices = 0;

    if (auto feature = lowering.back_end.wasm_feature_missing(row)) {
        lowering.refuse(e.where(), "expr.call", *feature);
        return b.integer(vir::Type::I32, 0);
    }
    for (Expression argument : e.arguments()) {
        if (frontend::wasm_builtin_takes_constant(row, operands + choices)) {
            auto choice = lowering.constant(argument);
            if (!choice || (row.form == frontend::WasmBuiltinForm::Throw &&
                            static_cast<uint64_t>(*choice) >=
                                frontend::wasm_throw_instructions.size())) {
                lowering.refuse(argument.where(), "expr.call",
                                "this argument, which has to be a constant");
                return b.integer(vir::Type::I32, 0);
            }
            bytes[choices++] = static_cast<uint8_t>(*choice & 31);
        } else if (argument.type().as_vector()) {
            auto x = vectors.operand(argument);
            if (!x) {
                lowering.refuse(argument.where(), "expr.call",
                                "a vector operand of this builtin");
                return b.integer(vir::Type::I32, 0);
            }
            values[operands++] =
                b.load_vector(x->at, vir::Type::I64x2, x->align);
        } else {
            values[operands++] = lowering.expression(argument, b);
        }
    }
    const Value made = codegen::gen::WasmLaneOperations(b).builtin(
        row, values.data(), operands, bytes);
    if (!e.type().as_vector())
        return made;
    Value to;
    if (into)
        to = *into;
    else
        to = lowering.temporary(e.type(), b);
    b.store_vector(to, made, 16);
    return to;
}

} // namespace cplusplus::sema2

} // extern "C++"
