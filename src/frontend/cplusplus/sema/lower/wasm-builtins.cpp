/*
 * wasm-builtins.cpp: wasm-builtins.h.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

WasmBuiltins::Value WasmBuiltins::call(Expression e, Optional<Value> into)
{
    const frontend::WasmBuiltin &row = *frontend::wasm_builtin_named(
        e.called().builtin_descriptor()->spelling);
    if (auto feature = lowering.back_end.wasm_feature_missing(row)) {
        lowering.refuse(e.where(), "expr.call", *feature);
        return b.integer(vir::Type::I32, 0);
    }
    CalledBuiltin call(lowering, b, e, into);
    if (auto made = codegen::gen::WasmLaneOperations(b).call(row, call))
        return *made;
    lowering.refuse(e.where(), "expr.call",
                    "an argument of this builtin, which has to be a constant");
    return b.integer(vir::Type::I32, 0);
}

} // namespace cplusplus::sema

} // extern "C++"
